#include "ValueOps.h"
#include "ValueStorage.h"

#include <algorithm>
#include <stdexcept>

namespace {
using namespace value_detail;

void requireSameType(const Value &lhs, const Value &rhs) {
  if (lhs.type() != rhs.type())
    throw std::logic_error("Binary operands must have matching types");
}

std::pair<std::int64_t, std::int64_t> integers(const Value &lhs,
                                             const Value &rhs) {
  if (lhs.type() != INT_VALUE || rhs.type() != INT_VALUE)
    throw std::logic_error("Arithmetic operands must be integers");
  return {integer(lhs), integer(rhs)};
}

template <class T> int scalarCompare(const T &lhs, const T &rhs) {
  return lhs < rhs ? -1 : lhs > rhs ? 1 : 0;
}

int compare(const Value &lhs, const Value &rhs);

int comparePair(const Value &leftKey, const Value &leftValue,
                const Value &rightKey, const Value &rightValue) {
  const int keyOrder = compare(leftKey, rightKey);
  return keyOrder ? keyOrder : compare(leftValue, rightValue);
}

// Borrow entries while sorting: ordering must not mutate either dictionary
// or depend on its hash-table iteration order.
using Entries = std::vector<const Dict::value_type *>;
Entries sortedEntries(const Dict &dict) {
  Entries entries;
  entries.reserve(dict.size());
  for (const auto &entry : dict)
    entries.push_back(&entry);
  std::sort(entries.begin(), entries.end(), [](const auto *a, const auto *b) {
    return comparePair(a->first, a->second, b->first, b->second) < 0;
  });
  return entries;
}

int compare(const Value &lhs, const Value &rhs) {
  requireSameType(lhs, rhs);
  switch (lhs.type()) {
  case INT_VALUE:
    return scalarCompare(integer(lhs), integer(rhs));
  case BOOL_VALUE:
    return scalarCompare(lhs.payload(), rhs.payload());
  case STRING_VALUE:
    return scalarCompare(storage<std::string>(lhs), storage<std::string>(rhs));
  case LIST_VALUE: {
    const auto &a = storage<List>(lhs), &b = storage<List>(rhs);
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
      if (const int order = compare(a[i], b[i]))
        return order;
    return scalarCompare(a.size(), b.size());
  }
  case TUPLE_VALUE: {
    const auto &a = storage<Pair>(lhs), &b = storage<Pair>(rhs);
    return comparePair(a.first, a.second, b.first, b.second);
  }
  case DICT_VALUE: {
    const auto &a = storage<Dict>(lhs), &b = storage<Dict>(rhs);
    if (const int order = scalarCompare(a.size(), b.size()))
      return order;
    const auto left = sortedEntries(a), right = sortedEntries(b);
    for (std::size_t i = 0; i < left.size(); ++i)
      if (const int order = comparePair(left[i]->first, left[i]->second,
                                        right[i]->first, right[i]->second))
        return order;
    return 0;
  }
  }
  throw std::logic_error("Unknown Value tag");
}
} // namespace

namespace value_ops {
Value add(const Value &lhs, const Value &rhs) {
  const auto [a, b] = integers(lhs, rhs);
  // Two signed 61-bit inputs cannot overflow a signed 64-bit sum.
  return Value::integer(a + b);
}

Value subtract(const Value &lhs, const Value &rhs) {
  const auto [a, b] = integers(lhs, rhs);
  return Value::integer(a - b);
}

Value multiply(const Value &lhs, const Value &rhs) {
  const auto [a, b] = integers(lhs, rhs);
  std::int64_t result;
  if (__builtin_mul_overflow(a, b, &result))
    throw std::out_of_range("Integer multiplication overflow");
  return Value::integer(result);
}

Value divide(const Value &lhs, const Value &rhs) {
  const auto [a, b] = integers(lhs, rhs);
  if (!b)
    throw std::domain_error("Division by zero");
  // The minimum Value integer / -1 fits int64_t; Value checks its own range.
  return Value::integer(a / b);
}

Value modulo(const Value &lhs, const Value &rhs) {
  const auto [a, b] = integers(lhs, rhs);
  if (!b)
    throw std::domain_error("Remainder by zero");
  return Value::integer(a % b);
}

Value concat(const Value &lhs, const Value &rhs) {
  requireSameType(lhs, rhs);
  switch (lhs.type()) {
  case STRING_VALUE:
    return Value::string(storage<std::string>(lhs) + storage<std::string>(rhs));
  case LIST_VALUE: {
    auto result = storage<List>(lhs);
    const auto &right = storage<List>(rhs);
    result.insert(result.end(), right.begin(), right.end());
    return Value::list(std::move(result));
  }
  case DICT_VALUE: {
    // Value::dict resolves repeated keys using the last supplied value.
    std::vector<Pair> entries;
    for (const auto &entry : storage<Dict>(lhs))
      entries.emplace_back(entry.first, entry.second);
    for (const auto &entry : storage<Dict>(rhs))
      entries.emplace_back(entry.first, entry.second);
    return Value::dict(std::move(entries));
  }
  default:
    throw std::logic_error("Concatenation requires strings, lists or dictionaries");
  }
}

Value equal(const Value &lhs, const Value &rhs) {
  requireSameType(lhs, rhs);
  return Value::boolean(lhs == rhs);
}

Value notEqual(const Value &lhs, const Value &rhs) {
  requireSameType(lhs, rhs);
  return Value::boolean(!(lhs == rhs));
}

Value less(const Value &lhs, const Value &rhs) {
  return Value::boolean(compare(lhs, rhs) < 0);
}

Value lessEqual(const Value &lhs, const Value &rhs) {
  return Value::boolean(compare(lhs, rhs) <= 0);
}

Value greater(const Value &lhs, const Value &rhs) {
  return Value::boolean(compare(lhs, rhs) > 0);
}

Value greaterEqual(const Value &lhs, const Value &rhs) {
  return Value::boolean(compare(lhs, rhs) >= 0);
}

std::int64_t asInt(const Value &value) {
  if (value.type() != INT_VALUE)
    throw std::logic_error("Operand must be an integer");
  return integer(value);
}

bool asBool(const Value &value) {
  if (value.type() != BOOL_VALUE)
    throw std::logic_error("Logical operand must be a boolean");
  return value.payload() != 0;
}

const std::string &asString(const Value &value) {
  if (value.type() != STRING_VALUE)
    throw std::logic_error("Operand must be a string");
  return storage<std::string>(value);
}
} // namespace value_ops

Value get(const Value &container, const Value &key) {
  using namespace value_detail;
  if (container.type() == DICT_VALUE) {
    const auto &dict = storage<Dict>(container);
    const auto entry = dict.find(key);
    if (entry == dict.end())
      throw std::out_of_range("Dictionary key not found");
    return entry->second;
  }
  const auto index = value_ops::asInt(key);
  if (index < 0)
    throw std::out_of_range("Negative container index");
  const auto position = static_cast<std::size_t>(index);
  switch (container.type()) {
  case STRING_VALUE:
    return Value::integer(static_cast<unsigned char>(
        storage<std::string>(container).at(position)));
  case LIST_VALUE:
    return storage<List>(container).at(position);
  case TUPLE_VALUE: {
    const auto &pair = storage<Pair>(container);
    if (position > 1)
      throw std::out_of_range("Tuple index must be 0 or 1");
    return position == 0 ? pair.first : pair.second;
  }
  default:
    throw std::logic_error("Indexing requires a container or tuple");
  }
}
