#include "Builtins.h"
#include "ValueOps.h"

#include <cassert>
#include <stdexcept>

template <class Error, class Action> void rejects(Action action) {
  try { action(); assert(false && "expected an error"); }
  catch (const Error &) {}
}

int main() {
  auto i = [](std::int64_t n) { return Value::integer(n); };
  auto s = [](const char *text) { return Value::string(text); };
  auto call = [](const std::string &name, std::vector<Value> args) {
    return evalBuiltin(name, args);
  };
  auto list = Value::list({i(1), i(2)});
  auto dict = Value::dict({{s("a"), i(3)}, {s("b"), i(4)}});
  auto pair = Value::pair(i(5), s("six"));
  for (const auto &value : {s("ab"), list, dict})
    assert(call("len", {value}) == i(2));
  assert(call("at", {s("ab"), i(1)}) == i('b'));
  assert(call("at", {list, i(1)}) == i(2));
  assert(call("at", {dict, s("b")}) == i(4));
  assert(call("get", {pair, i(0)}) == i(5));
  assert(call("get", {pair, i(1)}) == s("six"));
  assert(call("sum", {list}) == i(3));
  assert(call("sum", {dict}) == i(7));
  assert(call("sum", {Value::list({})}) == i(0));
  assert(call("sum", {Value::dict({})}) == i(0));
  assert(call("trim", {s(" \t hello world\r\n")}) == s("hello world"));
  assert(call("trim", {s(" \n\t")}) == s(""));
  assert(call("trim", {s("")}) == s(""));
  assert(call("concat", {Value::list({s("a"), s("bc")})}) == s("abc"));
  assert(call("concat", {Value::list({list, list})}) ==
         Value::list({i(1), i(2), i(1), i(2)}));
  assert(call("concat", {Value::list({dict, Value::dict({{s("a"), i(9)}})})}) ==
         Value::dict({{s("a"), i(9)}, {s("b"), i(4)}}));
  for (const auto &empty : {s(""), Value::list({}), Value::dict({})}) {
    std::vector<Value> args{Value::list({})};
    assert(evalBuiltin("concat", args, empty.type()) == empty);
  }

  // Dictionary projections agree on order and preserve corresponding pairs.
  auto keys = call("keys", {dict});
  auto vals = call("vals", {dict});
  auto pairs = call("keyvals", {dict});
  assert(call("len", {keys}) == i(2));
  for (int n = 0; n < 2; ++n) {
    auto key = ::get(keys, i(n));
    auto value = ::get(vals, i(n));
    assert(::get(dict, key) == value);
    assert(::get(pairs, i(n)) == Value::pair(key, value));
  }

  // Mutation detaches the outer container; copies retain their old contents.
  std::vector<Value> args{list, i(1), i(9)};
  evalBuiltin("insert", args);
  assert(args[0] == Value::list({i(1), i(9), i(2)}));
  assert(list == Value::list({i(1), i(2)}));
  args = {args[0], i(1)};
  assert(evalBuiltin("remove", args) == i(9));
  assert(args[0] == list);
  args = {list, i(3)};
  evalBuiltin("push", args);
  assert(args[0] == Value::list({i(1), i(2), i(3)}));
  args.resize(1);
  assert(evalBuiltin("pop", args) == i(3));
  assert(args[0] == list);
  args = {s("ac"), i(1), i('b')};
  evalBuiltin("insert", args);
  assert(args[0] == s("abc"));
  args = {args[0], i(255)};
  evalBuiltin("push", args);
  args.resize(1);
  assert(evalBuiltin("pop", args) == i(255));
  args = {args[0], i(1)};
  assert(evalBuiltin("remove", args) == i('b'));
  assert(args[0] == s("ac"));
  args = {dict, s("a"), i(8)};
  evalBuiltin("insert", args);
  assert(::get(args[0], s("a")) == i(8));
  assert(::get(dict, s("a")) == i(3));
  args = {args[0], s("a")};
  assert(evalBuiltin("remove", args) == i(8));
  assert(args[0] == Value::dict({{s("b"), i(4)}}));

  // Sharing the old container as the inserted value must not create a cycle.
  auto nested = Value::list({});
  args = {nested, nested};
  evalBuiltin("push", args);
  assert(args[0] == Value::list({Value::list({})}));
  assert(nested == Value::list({}));

  for (auto key : {i(-1), i(2)})
    rejects<std::out_of_range>([&] { call("at", {list, key}); });
  rejects<std::out_of_range>([&] { call("at", {dict, s("missing")}); });
  rejects<std::out_of_range>([&] { call("get", {pair, i(2)}); });
  rejects<std::out_of_range>([&] { call("pop", {Value::list({})}); });
  rejects<std::out_of_range>([&] { call("pop", {s("")}); });
  rejects<std::logic_error>([&] { call("at", {pair, i(0)}); });
  rejects<std::logic_error>([&] { call("get", {list, i(0)}); });
  rejects<std::logic_error>([&] { call("push", {dict, i(1)}); });
  rejects<std::logic_error>([&] { call("sum", {s("abc")}); });
  rejects<std::logic_error>([&] { call("len", {}); });
  rejects<std::logic_error>([&] { call("unknown", {list}); });
  rejects<std::runtime_error>([&] { call("concat", {Value::list({})}); });
  args = {s("ok"), i(300)};
  rejects<std::out_of_range>([&] { evalBuiltin("push", args); });
  assert(args[0] == s("ok"));
  args = {dict, s("missing")};
  rejects<std::out_of_range>([&] { evalBuiltin("remove", args); });
  assert(args[0] == dict);
  args = {list, i(3), i(9)};
  rejects<std::out_of_range>([&] { evalBuiltin("insert", args); });
  assert(args[0] == list);
  const auto limit = std::int64_t{1} << 60;
  rejects<std::out_of_range>([&] {
    call("sum", {Value::list({i(limit - 1), i(1)})});
  });
  assert(call("sum", {Value::list({i(limit - 1), i(1), i(-1)})}) == i(limit - 1));
  assert(builtinMutates("insert") && builtinMutates("remove"));
  assert(builtinMutates("push") && builtinMutates("pop"));
  assert(!builtinMutates("get") && !builtinMutates("concat"));

  // Unique outer allocations survive mutation. Shared ones detach once,
  // then reuse the detached allocation on subsequent updates.
  for (auto container : {s("a"), Value::list({i(1)}),
                         Value::dict({{s("a"), i(1)}})}) {
    std::vector<Value> unique;
    // The initializer_list above owns a reference; detach it first.
    container.makeUnique();
    const auto originalAddress = container.payload();
    unique.push_back(std::move(container));
    const bool dictKind = unique[0].type() == DICT_VALUE;
    unique.push_back(dictKind ? s("b") : i(1));
    unique.push_back(i(65));
    evalBuiltin("insert", unique);
    assert(unique[0].payload() == originalAddress);
    Value alias = unique[0];
    evalBuiltin("insert", unique);
    const auto detachedAddress = unique[0].payload();
    assert(detachedAddress != originalAddress);
    assert(alias.payload() == originalAddress);
    evalBuiltin("insert", unique);
    assert(unique[0].payload() == detachedAddress);
    unique.resize(2);
    evalBuiltin("remove", unique);
    assert(unique[0].payload() == detachedAddress);
  }
}
