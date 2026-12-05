#ifndef MEM_H
#define MEM_H

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>

// A refcounted heap object, independent of Value and its packed representation.
// T owns its contents: its copy constructor acquires any nested ownership and
// its destructor releases it. In particular, a vector of raw integer handles
// needs an ownership-aware wrapper if those handles refer to other objects.
// Counts are single-threaded. Every owning pointer needs a matching release().
template <class T>
class Mem {
private:
  std::size_t refs_ = 1;
  T data_;

  template <class... Args>
  explicit Mem(Args &&...args) : data_(std::forward<Args>(args)...) {}
  ~Mem() noexcept = default;

public:
  Mem(const Mem &) = delete;
  Mem &operator=(const Mem &) = delete;
  Mem(Mem &&) = delete;
  Mem &operator=(Mem &&) = delete;

  // Returns a new allocation with one owning reference.
  template <class... Args>
  static Mem *create(Args &&...args) {
    return new Mem(std::forward<Args>(args)...);
  }

  // Give another owner this same pointer; does not copy the contents.
  // Merely reading or borrowing the object does not call share().
  Mem *share() {
    if (refs_ == std::numeric_limits<std::size_t>::max())
      throw std::overflow_error("Mem reference count overflow");
    ++refs_;
    return this;
  }

  // Discard one owning reference. The last release destroys T and this Mem.
  void release() noexcept {
    if (--refs_ == 0)
      delete this;
  }

  bool shared() const noexcept { return refs_ > 1; }

  // Independent allocation with count 1, using T's copy constructor.
  // Does not release or change this object; a failed copy leaves it untouched.
  Mem *clone() const { return create(data_); }

  // Read-only borrow, valid while an owner keeps this object alive and it is
  // not modified. Reading does not acquire ownership.
  const T &data() const noexcept { return data_; }

  // Mutable borrow only for an exclusive owner. The caller handles COW:
  // clone if shared, modify the clone, replace its owning pointer, then release
  // the old object. Release the clone if preparing the update fails.
  // End this borrow before sharing, cloning, or releasing the object. Mem
  // cannot track escaped references or roll back a throwing mutation of T.
  T &writable() {
    if (shared())
      throw std::logic_error("Cannot modify a shared Mem object");
    return data_;
  }
};

#endif
