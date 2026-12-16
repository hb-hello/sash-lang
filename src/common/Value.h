#ifndef VALUE_H
#define VALUE_H

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

enum ValueType : std::uint8_t {
  INT_VALUE,
  BOOL_VALUE,
  STRING_VALUE,
  LIST_VALUE,
  DICT_VALUE,
  TUPLE_VALUE
};

// [ tag: 3 bits | payload: 61 bits ]. Tags 6 and 7 are reserved.
inline constexpr unsigned VALUE_TAG_BITS = 3;
inline constexpr unsigned VALUE_PAYLOAD_BITS = 64 - VALUE_TAG_BITS;
inline constexpr std::uint64_t VALUE_PAYLOAD_MASK =
    (std::uint64_t{1} << VALUE_PAYLOAD_BITS) - 1;

// An owning value whose only data is the packed word.
class Value {
private:
  std::uint64_t bits_ = 0;

  explicit Value(std::uint64_t bits) noexcept : bits_(bits) {}

  // Defined only in Value.C; allocation and storage types stay internal.
  template <class T> static Value allocate(ValueType tag, T data);

public:
  // Integer zero is also the empty state left behind by a move.
  Value() noexcept = default;

  // Copy shares indirect storage; move transfers ownership and resets the
  // source to integer zero. Copies of immediate values just copy the bits.
  Value(const Value &other);
  Value(Value &&other) noexcept;
  ~Value() noexcept;

  // Copy assignment acquires the replacement before releasing the old value;
  // on failure, *this is unchanged. Both assignments handle self-assignment.
  Value &operator=(const Value &other);
  Value &operator=(Value &&other) noexcept;

  // Factories return owned values. Integer payloads are signed 61-bit values
  // in [-2^60, 2^60 - 1]; integer() throws out_of_range outside that range.
  static Value integer(std::int64_t number);
  static Value boolean(bool flag);

  // Inputs are taken by value: pass an lvalue to copy or a temporary/moved
  // object to transfer ownership. These input types do not expose or dictate
  // the internal heap representation. Nested Values manage their own refs.
  static Value string(std::string text);
  static Value list(std::vector<Value> elements);
  static Value pair(Value first, Value second);

  // Build a dictionary from entries in source order. Keys use content hashing
  // and equality; for duplicate keys, the last entry's value wins.
  static Value dict(std::vector<std::pair<Value, Value>> entries);

  // Detach shared heap storage before mutation; exclusive storage is reused.
  // Only the outer object is copied. Nested values retain their ownership.
  void makeUnique();

  ValueType type() const noexcept {
    return static_cast<ValueType>(bits_ >> VALUE_PAYLOAD_BITS);
  }
  std::uint64_t payload() const noexcept { return bits_ & VALUE_PAYLOAD_MASK; }

private:
  // Internal construction from an already encoded payload. For an indirect
  // tag, adopts ONE existing owned reference; does not increment its count.
  // The caller must supply a valid allocation matching the tag, and gives up
  // ownership only on success. Never use this to copy a borrowed pointer:
  // copy the owning Value instead. payload() itself is only a borrowed view
  // of the bits and does not transfer or extend ownership.
  static Value pack(ValueType tag, std::uint64_t bits) {
    if (tag > TUPLE_VALUE)
      throw std::invalid_argument("Unknown Value tag");
    if (bits > VALUE_PAYLOAD_MASK)
      throw std::out_of_range("Payload does not fit in a Value");
    return Value((static_cast<std::uint64_t>(tag) << VALUE_PAYLOAD_BITS) |
                 bits);
  }

public:
  // Prints literal-style contents recursively without acquiring ownership.
  // Strings are quoted/escaped; dictionary entry order is unspecified.
  void print(std::ostream &out) const;

  // Compare tags and contents recursively, not allocation addresses. Strings
  // compare by contents; lists and pairs by ordered elements; dictionaries
  // by entries regardless of insertion order. Different tags are unequal.
  bool operator==(const Value &other) const;

  // Content hash consistent with equality: equal values have equal hashes.
  // Includes the tag and recursively hashes contents; dictionary hashing is
  // independent of entry order. Collisions do not imply equality.
  // Both operations require acyclic values. Storage stays read-only to
  // callers; COW updates must preserve acyclicity and stored key contents.
  std::size_t hash() const;
};

static_assert(sizeof(Value) == sizeof(std::uint64_t));

// For unordered_map<Value, Value, ValueHash>; std::equal_to<Value> uses ==.
struct ValueHash {
  std::size_t operator()(const Value &v) const { return v.hash(); }
};

// Free helpers borrow rather than copy, avoiding refcount changes on reads.
inline ValueType type(const Value &v) noexcept { return v.type(); }
inline std::uint64_t payload(const Value &v) noexcept { return v.payload(); }
inline void printValue(std::ostream &out, const Value &v) { v.print(out); }

#endif
