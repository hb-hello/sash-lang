#include "Builtins.h"

#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"
#include "ValueOps.h"
#include "ValueStorage.h"

#include <cassert>
#include <cctype>
#include <iostream>
#include <limits>
#include <unordered_map>

namespace {

CheckResult checkMutableVariable(TypeStore &,
                                 const std::vector<ExprNode *> &args,
                                 const Type *) {
  assert(!args.empty());
  auto *variable = dynamic_cast<VarExpr *>(args[0]);
  Bindings *bindings = variable ? variable->bindings() : nullptr;
  if (!bindings || *bindings->get<NameKind>() != NameKind::VARIABLE)
    return {false, "the first argument must be a writable variable"};
  if (bindings->get<ReadOnly>())
    return {false, "variable '" + variable->name() + "' is read-only"};
  return {true, std::nullopt};
}

CheckResult checkGet(TypeStore &types, const std::vector<ExprNode *> &args,
                     const Type *callType) {
  assert(args.size() == 2);
  auto *position = dynamic_cast<ValueExpr *>(args[1]);
  if (!position || position->value().type() != Literal::INT_VALUE ||
      (position->value().integer() != 0 && position->value().integer() != 1))
    return {false, "the position must be the literal 0 or 1"};
  const Type *pair = resolve(callType->param(0));
  assert(pair->kind == Type::TUPLE);
  const Type *selected = pair->args[position->value().integer()];
  if (!types.unify(callType->result(), selected))
    return {false, "result type does not match the selected tuple component"};
  return {true, std::nullopt};
}

// Register compile-time checks by their protected built-in names.
const std::unordered_map<std::string, BuiltinCheck> checks = {
    {"push", checkMutableVariable},
    {"pop", checkMutableVariable},
    {"insert", checkMutableVariable},
    {"remove", checkMutableVariable},
    {"get", checkGet}};

} // namespace

CheckResult checkBuiltin(const std::string &name, TypeStore &types,
                         const std::vector<ExprNode *> &args,
                         const Type *callType) {
  auto found = checks.find(name);
  if (found == checks.end())
    return {true, std::nullopt};
  return found->second(types, args, callType);
}

namespace {
using namespace value_detail;

enum class RuntimeBuiltin {
  Len, At, Get, Insert, Remove, Push, Pop, Keys, Vals, Keyvals, Concat, Sum, Trim,
  Print
};
template <RuntimeBuiltin op>
Value evalNative(std::span<Value> args, std::optional<ValueType> resultType);

struct RuntimeEntry { std::size_t arity; BuiltinDef definition; };
const std::unordered_map<std::string, RuntimeEntry> runtimeBuiltins = {
    {"print", {1, {evalNative<RuntimeBuiltin::Print>, false}}},
    {"len", {1, {evalNative<RuntimeBuiltin::Len>, false}}},
    {"at", {2, {evalNative<RuntimeBuiltin::At>, false}}},
    {"get", {2, {evalNative<RuntimeBuiltin::Get>, false}}},
    {"insert", {3, {evalNative<RuntimeBuiltin::Insert>, true}}},
    {"remove", {2, {evalNative<RuntimeBuiltin::Remove>, true}}},
    {"push", {2, {evalNative<RuntimeBuiltin::Push>, true}}},
    {"pop", {1, {evalNative<RuntimeBuiltin::Pop>, true}}},
    {"keys", {1, {evalNative<RuntimeBuiltin::Keys>, false}}},
    {"vals", {1, {evalNative<RuntimeBuiltin::Vals>, false}}},
    {"keyvals", {1, {evalNative<RuntimeBuiltin::Keyvals>, false}}},
    {"concat", {1, {evalNative<RuntimeBuiltin::Concat>, false}}},
    {"sum", {1, {evalNative<RuntimeBuiltin::Sum>, false}}},
    {"trim", {1, {evalNative<RuntimeBuiltin::Trim>, false}}}};

void requireTag(const Value &value, ValueType tag) {
  if (value.type() != tag)
    throw std::logic_error("Invalid builtin argument type");
}

std::size_t containerSize(const Value &value) {
  switch (value.type()) {
  case STRING_VALUE: return storage<std::string>(value).size();
  case LIST_VALUE: return storage<List>(value).size();
  case DICT_VALUE: return storage<Dict>(value).size();
  default: throw std::logic_error("Expected a string, list or dictionary");
  }
}

Value sizeValue(std::size_t size) {
  if (size >= (std::uint64_t{1} << 60))
    throw std::out_of_range("Container length does not fit in an integer");
  return Value::integer(static_cast<std::int64_t>(size));
}

std::size_t indexOf(const Value &key, std::size_t size, bool inserting) {
  const auto index = value_ops::asInt(key);
  if (index < 0 || static_cast<std::uint64_t>(index) > size ||
      (!inserting && static_cast<std::uint64_t>(index) == size))
    throw std::out_of_range("Container index out of range");
  return static_cast<std::size_t>(index);
}

char character(const Value &value) {
  const auto code = value_ops::asInt(value);
  if (code < 0 || code > std::numeric_limits<unsigned char>::max())
    throw std::out_of_range("String character must be a byte in 0..255");
  return static_cast<char>(static_cast<unsigned char>(code));
}

Value dictionary(Dict data) {
  std::vector<Pair> entries;
  entries.reserve(data.size());
  for (const auto &entry : data)
    entries.emplace_back(entry.first, entry.second);
  return Value::dict(std::move(entries));
}

Value emptyContainer(ValueType type) {
  switch (type) {
  case STRING_VALUE: return Value::string("");
  case LIST_VALUE: return Value::list({});
  case DICT_VALUE: return Value::dict({});
  default: throw std::logic_error("concat result must be a container");
  }
}

// Prepare an independent outer container before publishing it. Nested Values
// stay shared and immutable, preserving value semantics even for self-inserts.
Value insertElement(Value &container, const Value &key, const Value &value) {
  switch (container.type()) {
  case STRING_VALUE: {
    auto text = storage<std::string>(container);
    text.insert(indexOf(key, text.size(), true), 1, character(value));
    container = Value::string(std::move(text));
    break;
  }
  case LIST_VALUE: {
    auto list = storage<List>(container);
    const auto index = indexOf(key, list.size(), true);
    list.insert(list.begin() + index, value);
    container = Value::list(std::move(list));
    break;
  }
  case DICT_VALUE: {
    auto dict = storage<Dict>(container);
    dict.insert_or_assign(key, value);
    container = dictionary(std::move(dict));
    break;
  }
  default: throw std::logic_error("insert requires a container");
  }
  return Value{};
}

Value removeElement(Value &container, const Value &key) {
  Value removed = ::get(container, key);
  switch (container.type()) {
  case STRING_VALUE: {
    auto text = storage<std::string>(container);
    text.erase(indexOf(key, text.size(), false), 1);
    container = Value::string(std::move(text));
    break;
  }
  case LIST_VALUE: {
    auto list = storage<List>(container);
    const auto index = indexOf(key, list.size(), false);
    list.erase(list.begin() + index);
    container = Value::list(std::move(list));
    break;
  }
  case DICT_VALUE: {
    auto dict = storage<Dict>(container);
    dict.erase(key);
    container = dictionary(std::move(dict));
    break;
  }
  default: throw std::logic_error("remove requires a container");
  }
  return removed;
}
} // namespace

bool builtinMutates(const std::string &name) {
  const auto found = runtimeBuiltins.find(name);
  if (found == runtimeBuiltins.end())
    throw std::logic_error("Unknown builtin: " + name);
  return found->second.definition.mutatesFirst;
}

Value evalBuiltin(const std::string &name, std::span<Value> args,
                  std::optional<ValueType> resultType) {
  const auto found = runtimeBuiltins.find(name);
  if (found == runtimeBuiltins.end())
    throw std::logic_error("Unknown builtin: " + name);
  if (args.size() != found->second.arity)
    throw std::logic_error("Wrong argument count for builtin: " + name);
  return found->second.definition.eval(args, resultType);
}

namespace {
template <RuntimeBuiltin op>
Value evalNative(std::span<Value> args, std::optional<ValueType> resultType) {
  Value &first = args[0];
  switch (op) {
  case RuntimeBuiltin::Len:
    return sizeValue(containerSize(first));
  case RuntimeBuiltin::At:
    containerSize(first); // Excludes tuples, which use get instead.
    return ::get(first, args[1]);
  case RuntimeBuiltin::Get:
    requireTag(first, TUPLE_VALUE);
    return ::get(first, args[1]);
  case RuntimeBuiltin::Insert:
    return insertElement(first, args[1], args[2]);
  case RuntimeBuiltin::Remove:
    return removeElement(first, args[1]);
  case RuntimeBuiltin::Push:
  case RuntimeBuiltin::Pop: {
    if (first.type() != LIST_VALUE && first.type() != STRING_VALUE)
      throw std::logic_error("push/pop requires a list or string");
    const auto size = containerSize(first);
    if (op == RuntimeBuiltin::Push)
      return insertElement(first, sizeValue(size), args[1]);
    if (!size)
      throw std::out_of_range("Cannot pop an empty container");
    return removeElement(first, sizeValue(size - 1));
  }
  case RuntimeBuiltin::Keys:
  case RuntimeBuiltin::Vals:
  case RuntimeBuiltin::Keyvals: {
    requireTag(first, DICT_VALUE);
    List result;
    for (const auto &[key, value] : storage<Dict>(first)) {
      if (op == RuntimeBuiltin::Keys) result.push_back(key);
      else if (op == RuntimeBuiltin::Vals) result.push_back(value);
      else result.push_back(Value::pair(key, value));
    }
    return Value::list(std::move(result));
  }
  case RuntimeBuiltin::Concat: {
    requireTag(first, LIST_VALUE);
    const auto &list = storage<List>(first);
    if (list.empty()) {
      if (!resultType)
        throw std::runtime_error("Empty concat requires a resolved container type");
      return emptyContainer(*resultType);
    }
    const auto tag = list.front().type();
    if (resultType && *resultType != tag)
      throw std::logic_error("concat result type does not match its elements");
    Value result = emptyContainer(tag);
    for (const Value &part : list)
      result = value_ops::concat(result, part);
    return result;
  }
  case RuntimeBuiltin::Sum: {
    // The final sum, not hash-table iteration order, determines overflow.
    // A size_t-sized collection of signed 61-bit ints fits this accumulator.
    __int128 total = 0;
    if (first.type() == LIST_VALUE) {
      for (const Value &value : storage<List>(first))
        total += value_ops::asInt(value);
    } else if (first.type() == DICT_VALUE) {
      for (const auto &[key, value] : storage<Dict>(first))
        total += value_ops::asInt(value);
    } else throw std::logic_error("sum requires a list or dictionary");
    const auto limit = __int128{1} << 60;
    if (total < -limit || total >= limit)
      throw std::out_of_range("sum result does not fit in an integer");
    return Value::integer(static_cast<std::int64_t>(total));
  }
  case RuntimeBuiltin::Trim: {
    requireTag(first, STRING_VALUE);
    const auto &text = storage<std::string>(first);
    std::size_t begin = 0, end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return Value::string(text.substr(begin, end - begin));
  }
  case RuntimeBuiltin::Print:
    if (first.type() == STRING_VALUE)
      std::cout << value_ops::asString(first);
    else
      first.print(std::cout);
    std::cout << '\n';
    return Value{};
  }
  throw std::logic_error("Unknown builtin operation");
}

} // namespace

std::vector<Builtin> builtinSchemes(TypeStore &types) {
  std::vector<Builtin> builtins;
  auto add = [&](const char *name, const Type *type) {
    builtins.push_back({name, types.generalizeAll(type), runtimeBuiltins.at(name).definition});
  };
  auto container = [&](const Type *key, const Type *value) {
    return types.cont(key, value, types.freshVar(), types.freshVar());
  };

  // print : A -> void
  add("print", types.funOf({types.freshVar()}, types.voidType()));
  // len : cont(K,V,D,S) -> int
  add("len", types.funOf({container(types.freshVar(), types.freshVar())},
                         types.intType()));
  {
    // at : cont(K,V,D,S) * K -> V
    const Type *k = types.freshVar(), *v = types.freshVar();
    add("at", types.funOf({container(k, v), k}, v));
  }
  {
    // insert : cont(K,V,D,S) * K * V -> void
    const Type *k = types.freshVar(), *v = types.freshVar();
    add("insert", types.funOf({container(k, v), k, v}, types.voidType()));
  }
  {
    // remove : cont(K,V,D,S) * K -> V
    const Type *k = types.freshVar(), *v = types.freshVar();
    add("remove", types.funOf({container(k, v), k}, v));
  }
  {
    // push : cont(K,V,0,S) * V -> void
    const Type *v = types.freshVar();
    const Type *c =
        types.cont(types.freshVar(), v, types.zero(), types.freshVar());
    add("push", types.funOf({c, v}, types.voidType()));
  }
  {
    // pop : cont(K,V,0,S) -> V
    const Type *v = types.freshVar();
    const Type *c =
        types.cont(types.freshVar(), v, types.zero(), types.freshVar());
    add("pop", types.funOf({c}, v));
  }
  {
    // keys : Dict(K,V) -> List(K)
    const Type *k = types.freshVar(), *v = types.freshVar();
    add("keys", types.funOf({types.dictOf(k, v)}, types.listOf(k)));
  }
  {
    // vals : Dict(K,V) -> List(V)
    const Type *k = types.freshVar(), *v = types.freshVar();
    add("vals", types.funOf({types.dictOf(k, v)}, types.listOf(v)));
  }
  {
    // keyvals : Dict(K,V) -> List((K,V))
    const Type *k = types.freshVar(), *v = types.freshVar();
    add("keyvals",
        types.funOf({types.dictOf(k, v)}, types.listOf(types.tupleOf(k, v))));
  }
  {
    // concat : List(cont(K,V,D,S)) -> cont(K,V,D,S)
    const Type *c = container(types.freshVar(), types.freshVar());
    add("concat", types.funOf({types.listOf(c)}, c));
  }
  // sum : cont(K,int,D,0) -> int
  add("sum", types.funOf({types.cont(types.freshVar(), types.intType(),
                                     types.freshVar(), types.zero())},
                         types.intType()));
  // trim : String -> String
  add("trim", types.funOf({types.stringType()}, types.stringType()));
  // get : (A,B) * int -> R. checkGet connects R to the selected component.
  add("get", types.funOf({types.tupleOf(types.freshVar(), types.freshVar()),
                          types.intType()},
                         types.freshVar()));
  return builtins;
}
