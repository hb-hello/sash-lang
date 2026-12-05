#include "Builtins.h"

#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"

#include <cassert>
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

std::vector<Builtin> builtinSchemes(TypeStore &types) {
  std::vector<Builtin> builtins;
  auto add = [&](const char *name, const Type *type) {
    builtins.push_back({name, types.generalizeAll(type)});
  };
  auto container = [&](const Type *key, const Type *value) {
    return types.cont(key, value, types.freshVar(), types.freshVar());
  };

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
