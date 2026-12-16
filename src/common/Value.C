#include "Value.h"
#include "ValueStorage.h"

#include <functional>
#include <memory>
#include <ostream>
#include <type_traits>

using namespace value_detail;

Value::Value(const Value &other) : bits_(other.bits_) {
  visitHeap(other, [](auto *mem) { mem->share(); });
}

Value::Value(Value &&other) noexcept : bits_(std::exchange(other.bits_, 0)) {}

Value::~Value() noexcept {
  visitHeap(*this, [](auto *mem) { mem->release(); });
}

Value &Value::operator=(const Value &other) {
  if (this != &other) {
    Value replacement(other);
    std::swap(bits_, replacement.bits_);
  }
  return *this;
}

Value &Value::operator=(Value &&other) noexcept {
  if (this != &other) {
    Value replacement(std::move(other));
    std::swap(bits_, replacement.bits_);
  }
  return *this;
}

template <class T> Value Value::allocate(ValueType tag, T data) {
  static_assert(sizeof(std::uintptr_t) <= sizeof(std::uint64_t));
  auto release = [](Mem<T> *mem) { mem->release(); };
  std::unique_ptr<Mem<T>, decltype(release)> owned(
      Mem<T>::create(std::move(data)), release);
  Value result = pack(tag, reinterpret_cast<std::uintptr_t>(owned.get()));
  owned.release(); // result now owns the allocation; packing failure frees it.
  return result;
}

Value Value::integer(std::int64_t number) {
  constexpr auto limit = std::int64_t{1} << 60;
  if (number < -limit || number >= limit)
    throw std::out_of_range("Integer does not fit in a Value");
  return pack(INT_VALUE, static_cast<std::uint64_t>(number) & VALUE_PAYLOAD_MASK);
}

Value Value::boolean(bool flag) { return pack(BOOL_VALUE, flag); }

void Value::makeUnique() {
  visitHeap(*this, [this](auto *mem) {
    if (mem->shared())
      *this = allocate(type(), mem->data());
  });
}

Value Value::string(std::string text) {
  return allocate(STRING_VALUE, std::move(text));
}

Value Value::list(std::vector<Value> elements) {
  return allocate(LIST_VALUE, std::move(elements));
}

Value Value::pair(Value first, Value second) {
  return allocate(TUPLE_VALUE, Pair(std::move(first), std::move(second)));
}

Value Value::dict(std::vector<std::pair<Value, Value>> entries) {
  Dict data;
  data.reserve(entries.size());
  for (auto &[key, value] : entries)
    data.insert_or_assign(std::move(key), std::move(value));
  return allocate(DICT_VALUE, std::move(data));
}

namespace {
void printString(std::ostream &out, const std::string &text) {
  out << '"';
  for (char ch : text) {
    switch (ch) {
    case '"': out << "\\\""; break;
    case '\\': out << "\\\\"; break;
    case '\n': out << "\\n"; break;
    case '\r': out << "\\r"; break;
    case '\t': out << "\\t"; break;
    default: out << ch;
    }
  }
  out << '"';
}

struct Printer {
  std::ostream &out;
  void operator()(std::int64_t number) const { out << std::to_string(number); }
  void operator()(bool flag) const { out << (flag ? "true" : "false"); }
  void operator()(const std::string &text) const { printString(out, text); }
  void operator()(const List &list) const {
    out << '[';
    bool first = true;
    for (const Value &element : list) {
      if (!first) out << ", ";
      first = false;
      element.print(out);
    }
    out << ']';
  }
  void operator()(const Pair &pair) const {
    out << '(';
    pair.first.print(out);
    out << ", ";
    pair.second.print(out);
    out << ')';
  }
  void operator()(const Dict &dict) const {
    out << '{';
    bool first = true;
    for (const auto &[key, value] : dict) {
      if (!first) out << ", ";
      first = false;
      key.print(out);
      out << ": ";
      value.print(out);
    }
    out << '}';
  }
};

std::size_t combine(std::size_t seed, std::size_t part) {
  return seed ^ (part + std::size_t{0x9e3779b9} + (seed << 6) + (seed >> 2));
}

struct ContentHash {
  template <class T> std::size_t operator()(const T &data) const {
    return std::hash<T>{}(data);
  }
  std::size_t operator()(const List &list) const {
    std::size_t hash = list.size();
    for (const Value &element : list)
      hash = combine(hash, element.hash());
    return hash;
  }
  std::size_t operator()(const Pair &pair) const {
    return combine(pair.first.hash(), pair.second.hash());
  }
  std::size_t operator()(const Dict &dict) const {
    // Entry hashes preserve key/value association; addition is commutative,
    // so iteration order and bucket layout cannot affect the dictionary hash.
    std::size_t hash = 0;
    for (const auto &[key, value] : dict)
      hash += combine(key.hash(), value.hash());
    return combine(dict.size(), hash);
  }
};
} // namespace

void Value::print(std::ostream &out) const { visitValue(*this, Printer{out}); }

bool Value::operator==(const Value &other) const {
  if (type() != other.type()) return false;
  if (bits_ == other.bits_) return true;
  return visitValue(*this, [&other](const auto &data) {
    using T = std::remove_cvref_t<decltype(data)>;
    if constexpr (std::is_same_v<T, std::int64_t>)
      return data == value_detail::integer(other);
    else if constexpr (std::is_same_v<T, bool>)
      return data == (other.payload() != 0);
    else
      return data == storage<T>(other);
  });
}

std::size_t Value::hash() const {
  return combine(static_cast<std::size_t>(type()), visitValue(*this, ContentHash{}));
}
