#ifndef VALUE_STORAGE_H
#define VALUE_STORAGE_H

#include "Mem.h"
#include "Value.h"

#include <unordered_map>

// Internal to value and builtin implementations. Evaluator code uses their
// public interfaces, never these storage types.
namespace value_detail {
using List = std::vector<Value>;
using Dict = std::unordered_map<Value, Value, ValueHash>;
using Pair = std::pair<Value, Value>;

template <class T> Mem<T> *memory(const Value &v) {
  return reinterpret_cast<Mem<T> *>(static_cast<std::uintptr_t>(v.payload()));
}

template <class T> const T &storage(const Value &v) {
  return memory<T>(v)->data();
}

template <class T> T &writableStorage(Value &v) {
  v.makeUnique();
  return memory<T>(v)->writable();
}

inline std::int64_t integer(const Value &v) {
  const auto bits = v.payload();
  return (bits & (std::uint64_t{1} << 60))
             ? -1 - static_cast<std::int64_t>(VALUE_PAYLOAD_MASK - bits)
             : static_cast<std::int64_t>(bits);
}

// Dispatch one value; the operation decides how to recurse. Arguments are
// borrowed for this call only. A visitor must return the same type for all
// cases and must not return a reference to an immediate argument.
template <class Visitor>
decltype(auto) visitValue(const Value &v, Visitor &&visit) {
  switch (v.type()) {
  case INT_VALUE: return visit(integer(v));
  case BOOL_VALUE: return visit(v.payload() != 0);
  case STRING_VALUE: return visit(storage<std::string>(v));
  case LIST_VALUE: return visit(storage<List>(v));
  case DICT_VALUE: return visit(storage<Dict>(v));
  case TUPLE_VALUE: return visit(storage<Pair>(v));
  }
  throw std::logic_error("Unknown Value tag");
}

// Ownership operations need the allocation rather than its contents.
template <class Visitor>
void visitHeap(const Value &v, Visitor &&visit) {
  switch (v.type()) {
  case INT_VALUE:
  case BOOL_VALUE: return;
  case STRING_VALUE: visit(memory<std::string>(v)); return;
  case LIST_VALUE: visit(memory<List>(v)); return;
  case DICT_VALUE: visit(memory<Dict>(v)); return;
  case TUPLE_VALUE: visit(memory<Pair>(v)); return;
  }
  throw std::logic_error("Unknown Value tag");
}
} // namespace value_detail

#endif
