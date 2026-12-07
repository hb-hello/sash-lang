#ifndef VALUE_OPS_H
#define VALUE_OPS_H

#include "Value.h"

#include <functional>
#include <string>
#include <utility>

// Operand callbacks return owning Values. Explicit sequencing guarantees
// left-to-right evaluation (passing left() and right() as call arguments
// would not). The operation borrows both values and returns an owning Value.
template <class Left, class Right, class Operation>
Value binaryOpEager(Left &&left, Right &&right, Operation &&operation) {
  const Value lhs = std::invoke(std::forward<Left>(left));
  const Value rhs = std::invoke(std::forward<Right>(right));
  return std::invoke(std::forward<Operation>(operation), lhs, rhs);
}

// The operation borrows the evaluated left operand and receives the RHS
// callback unevaluated. It must invoke that callback at most once, only if
// needed, and must not retain it or lhs beyond this call. A logical AND
// operation, for example, returns false immediately when lhs is false.
// Passing std::logical_and on two Values would not provide short-circuiting.
template <class Left, class Right, class Operation>
Value binaryOpLazy(Left &&left, Right &&right, Operation &&operation) {
  const Value lhs = std::invoke(std::forward<Left>(left));
  return std::invoke(std::forward<Operation>(operation), lhs,
                     std::forward<Right>(right));
}

// Runtime operations on Values. Implementations belong in ValueOps.C;
// tag dispatch, Mem and storage types remain implementation details.

namespace value_ops {
// Arithmetic accepts ints only. Results must fit Value's signed 61 bits;
// overflow and division/remainder by zero throw rather than wrap.
Value add(const Value &lhs, const Value &rhs);
Value subtract(const Value &lhs, const Value &rhs);
Value multiply(const Value &lhs, const Value &rhs);
Value divide(const Value &lhs, const Value &rhs);
Value modulo(const Value &lhs, const Value &rhs);

// Same-type strings, lists or dictionaries. Dictionary collisions use the
// RHS value. Neither input is modified.
Value concat(const Value &lhs, const Value &rhs);
Value equal(const Value &lhs, const Value &rhs);
Value notEqual(const Value &lhs, const Value &rhs);

// Same-type ordering: scalar order; lexicographic lists and pairs;
// dictionaries by size first, then lexicographically sorted key/value pairs.
Value less(const Value &lhs, const Value &rhs);
Value lessEqual(const Value &lhs, const Value &rhs);
Value greater(const Value &lhs, const Value &rhs);
Value greaterEqual(const Value &lhs, const Value &rhs);

// Checked scalar extraction for evaluator-side unary and lazy operations.
// No implicit conversions or truthiness conversion.
std::int64_t asInt(const Value &value);
bool asBool(const Value &value);
// Borrowed: valid while value, or a copy sharing its storage, is alive.
const std::string &asString(const Value &value);

// Callable operations for binaryOpLazy. Template definitions live here
// because the RHS callback type is supplied by the evaluator.
struct LogicalAnd {
  template <class Right>
  Value operator()(const Value &lhs, Right &&right) const {
    if (!asBool(lhs))
      return Value::boolean(false);
    return Value::boolean(asBool(std::invoke(std::forward<Right>(right))));
  }
};

struct LogicalOr {
  template <class Right>
  Value operator()(const Value &lhs, Right &&right) const {
    if (asBool(lhs))
      return Value::boolean(true);
    return Value::boolean(asBool(std::invoke(std::forward<Right>(right))));
  }
};
} // namespace value_ops

// Index strings, lists, dictionaries or tuples. Inputs are borrowed; the
// result owns its reference and releases it automatically on destruction.
// Unsupported tags (such as int/bool) throw std::logic_error rather than
// providing a default implementation. Invalid keys/indices are also errors.
Value get(const Value &container, const Value &key);

// container is an owning slot; key and replacement are borrowed. Detach a
// shared allocation before writing, replacing container's encoded pointer
// and releasing its old reference. Acquire replacement ownership before
// releasing the old element, since inputs may alias existing elements.
// Unsupported tags throw std::logic_error. Invalid keys/indices are errors;
// dictionaries may insert an absent key. Failures leave container unchanged.
void update(Value &container, const Value &key, const Value &replacement);

#endif
