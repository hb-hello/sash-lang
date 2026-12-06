#include "ValueOps.h"

#include <cassert>
#include <memory>
#include <stdexcept>
#include <vector>

template <class Error, class Action> void rejects(Action action) {
  try {
    action();
    assert(false && "expected an error");
  } catch (const Error &) {}
}

static void checkOperations() {
  namespace ops = value_ops;
  auto i = [](std::int64_t n) { return Value::integer(n); };
  const auto limit = std::int64_t{1} << 60;
  assert(ops::add(i(7), i(-3)) == i(4));
  assert(ops::subtract(i(7), i(-3)) == i(10));
  assert(ops::multiply(i(-7), i(3)) == i(-21));
  assert(ops::divide(i(-7), i(3)) == i(-2));
  assert(ops::modulo(i(-7), i(3)) == i(-1));
  assert(ops::modulo(i(-limit), i(-1)) == i(0));
  assert(ops::multiply(i(-limit), i(1)) == i(-limit));
  assert(ops::multiply(i(-limit), i(0)) == i(0));
  assert(ops::add(i(limit - 1), i(0)) == i(limit - 1));
  rejects<std::out_of_range>([&] { ops::add(i(limit - 1), i(1)); });
  rejects<std::out_of_range>([&] { ops::subtract(i(-limit), i(1)); });
  rejects<std::out_of_range>([&] { ops::multiply(i(limit - 1), i(2)); });
  rejects<std::out_of_range>([&] { ops::multiply(i(-limit), i(-limit)); });
  rejects<std::out_of_range>([&] { ops::divide(i(-limit), i(-1)); });
  rejects<std::domain_error>([&] { ops::divide(i(1), i(0)); });
  rejects<std::domain_error>([&] { ops::modulo(i(1), i(0)); });

  auto ordered = [](const Value &a, const Value &b) {
    assert(value_ops::less(a, b) == Value::boolean(true));
    assert(value_ops::lessEqual(a, b) == Value::boolean(true));
    assert(value_ops::greater(b, a) == Value::boolean(true));
    assert(value_ops::greaterEqual(b, a) == Value::boolean(true));
    assert(value_ops::less(b, a) == Value::boolean(false));
    assert(value_ops::lessEqual(b, a) == Value::boolean(false));
    assert(value_ops::greater(a, b) == Value::boolean(false));
    assert(value_ops::greaterEqual(a, b) == Value::boolean(false));
    assert(value_ops::equal(a, b) == Value::boolean(false));
    assert(value_ops::notEqual(a, b) == Value::boolean(true));
  };
  ordered(i(-4), i(3));
  ordered(Value::boolean(false), Value::boolean(true));
  ordered(Value::string("ab"), Value::string("b"));
  ordered(Value::list({}), Value::list({i(0)}));
  ordered(Value::list({i(1)}), Value::list({i(1), i(-100)}));
  // Elements take precedence over list length.
  ordered(Value::list({i(1), i(99)}), Value::list({i(2)}));
  ordered(Value::pair(i(1), Value::string("z")),
          Value::pair(i(2), Value::string("a")));
  ordered(Value::pair(i(1), Value::string("a")),
          Value::pair(i(1), Value::string("b")));
  ordered(Value::list({Value::list({i(1)})}),
          Value::list({Value::list({i(2)})}));

  // Dictionary length wins even when the keys would order oppositely.
  ordered(Value::dict({{i(99), i(0)}}),
          Value::dict({{i(1), i(0)}, {i(2), i(0)}}));
  ordered(Value::dict({}), Value::dict({{i(0), i(0)}}));
  // Equal-length dictionaries sort pairs, then compare keys and values.
  ordered(Value::dict({{i(2), i(9)}, {i(1), i(3)}}),
          Value::dict({{i(1), i(4)}, {i(2), i(0)}}));
  ordered(Value::dict({{i(2), i(0)}, {i(1), i(0)}}),
          Value::dict({{i(3), i(0)}, {i(1), i(0)}}));
  auto dict = Value::dict({{i(2), i(9)}, {i(1), i(3)}});
  auto reordered = Value::dict({{i(1), i(3)}, {i(2), i(9)}});
  assert(ops::equal(dict, reordered) == Value::boolean(true));
  assert(ops::less(dict, reordered) == Value::boolean(false));
  assert(ops::greater(dict, reordered) == Value::boolean(false));
  assert(ops::lessEqual(dict, reordered) == Value::boolean(true));
  assert(ops::greaterEqual(dict, reordered) == Value::boolean(true));
  assert(ops::notEqual(dict, reordered) == Value::boolean(false));
  ordered(Value::dict({{Value::list({i(1), i(9)}), dict}}),
          Value::dict({{Value::list({i(2)}), reordered}}));

  assert(ops::concat(Value::string("ab"), Value::string("cd")) ==
         Value::string("abcd"));
  auto list = Value::list({i(1)});
  assert(ops::concat(list, list) == Value::list({i(1), i(1)}));
  assert(list == Value::list({i(1)}));
  assert(ops::concat(dict, Value::dict({{i(1), i(8)}, {i(3), i(7)}})) ==
         Value::dict({{i(1), i(8)}, {i(2), i(9)}, {i(3), i(7)}}));
  assert(dict == reordered); // Concatenation preserves inputs.
  assert(ops::concat(dict, dict) == dict);
  for (const Value &value : {Value::string(""), Value::list({}), Value::dict({})})
    assert(ops::concat(value, value) == value);

  rejects<std::logic_error>([&] { ops::add(i(1), Value::boolean(true)); });
  rejects<std::logic_error>([&] { ops::concat(i(1), i(2)); });
  rejects<std::logic_error>([&] { ops::concat(list, dict); });
  rejects<std::logic_error>([&] { ops::less(i(1), Value::boolean(true)); });
  rejects<std::logic_error>([&] { ops::equal(i(1), Value::boolean(true)); });
  rejects<std::logic_error>([&] { ops::asBool(i(1)); });
  rejects<std::logic_error>([&] {
    binaryOpLazy([] { return Value::boolean(true); }, [&] { return i(1); },
                 ops::LogicalAnd{});
  });
  assert(binaryOpEager([&] { return i(2); }, [&] { return i(3); }, ops::add) == i(5));
}

int main() {
  checkOperations();
  std::vector<int> order;
  auto left = [&] {
    order.push_back(1);
    return Value::string("same");
  };
  auto right = [&] {
    order.push_back(2);
    return Value::string("same");
  };
  auto equal = [&](const Value &lhs, const Value &rhs) {
    order.push_back(3);
    return Value::boolean(lhs == rhs);
  };
  assert(binaryOpEager(left, right, equal) == Value::boolean(true));
  assert((order == std::vector<int>{1, 2, 3}));

  value_ops::LogicalAnd logicalAnd;
  value_ops::LogicalOr logicalOr;
  for (bool lhs : {false, true}) {
    for (bool rhs : {false, true}) {
      int leftCalls = 0, rightCalls = 0;
      auto evalLeft = [&] { ++leftCalls; return Value::boolean(lhs); };
      auto evalRight = [&] { ++rightCalls; return Value::boolean(rhs); };
      assert(binaryOpLazy(evalLeft, evalRight, logicalAnd) ==
             Value::boolean(lhs && rhs));
      assert(leftCalls == 1 && rightCalls == (lhs ? 1 : 0));
      leftCalls = rightCalls = 0;
      assert(binaryOpLazy(evalLeft, evalRight, logicalOr) ==
             Value::boolean(lhs || rhs));
      assert(leftCalls == 1 && rightCalls == (lhs ? 0 : 1));
    }
  }

  int failures = 0;
  auto failing = [&]() -> Value {
    ++failures;
    throw std::runtime_error("operand failed");
  };
  auto falseValue = [] { return Value::boolean(false); };
  assert(binaryOpLazy(falseValue, failing, logicalAnd) == Value::boolean(false));
  assert(failures == 0);
  try {
    binaryOpLazy(falseValue, failing, logicalOr);
    assert(false);
  } catch (const std::runtime_error &) {
    assert(failures == 1);
  }
  order.clear();
  try {
    binaryOpEager(failing, right, equal);
    assert(false);
  } catch (const std::runtime_error &) {
    assert(order.empty()); // No RHS or operation after LHS failure.
  }
  try {
    binaryOpEager(left, failing, equal);
    assert(false);
  } catch (const std::runtime_error &) {
    assert((order == std::vector<int>{1})); // No operation after RHS failure.
  }

  // Callbacks need not be copyable; a returned owning Value survives the
  // temporary operands used by the helper.
  auto retained = binaryOpEager(
      [owned = std::make_unique<Value>(Value::string("retained"))] {
        return *owned;
      }, right, [](const Value &lhs, const Value &) { return lhs; });
  assert(retained == Value::string("retained"));
}
