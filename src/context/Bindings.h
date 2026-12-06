#ifndef SASH_CONTEXT_BINDINGS_H
#define SASH_CONTEXT_BINDINGS_H

#include "UndoLog.h"

#include <any>
#include <cassert>
#include <memory>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

// The attributes associated with one symbol in one context. A scope supplies
// the Symbol -> Bindings association; this collection knows neither the
// symbol nor the meaning of its attributes.
//
// Each attribute is an ordinary, copyable value type, used as its own key.
// Use distinct wrapper structs for attributes with the same payload type:
// e.g. DeclaredType { const Type *value; } and ReturnType { const Type *value; }.
// Pointer payloads do not transfer ownership of the objects they point to.
class Bindings {
public:
  Bindings(const Bindings &) = delete;
  Bindings &operator=(const Bindings &) = delete;

  // Attaches an attribute. False if this type is already present, leaving
  // the existing attribute unchanged.
  template <class Attribute> bool insert(Attribute attribute) {
    checkType<Attribute>();
    return undo_.insert(attributes_, std::type_index(typeid(Attribute)),
                        std::any(std::move(attribute)));
  }

  // nullptr if absent. Returned pointers remain valid until these Bindings
  // are destroyed, or rollback removes their insertion. Inserting other
  // attributes does not invalidate them. Mutable access does not journal
  // assignments: use UndoLog::assign for changes that must roll back.
  template <class Attribute> Attribute *get() {
    checkType<Attribute>();
    auto found = attributes_.find(std::type_index(typeid(Attribute)));
    return found == attributes_.end()
               ? nullptr
               : std::any_cast<Attribute>(&found->second);
  }

  template <class Attribute> const Attribute *get() const {
    checkType<Attribute>();
    auto found = attributes_.find(std::type_index(typeid(Attribute)));
    return found == attributes_.end()
               ? nullptr
               : std::any_cast<Attribute>(&found->second);
  }

private:
  friend class BindingsStore;
  friend struct std::default_delete<Bindings>;
  explicit Bindings(UndoLog &undo) : undo_(undo) {}
  ~Bindings() = default;

  template <class Attribute> static constexpr void checkType() {
    static_assert(std::is_same_v<Attribute, std::decay_t<Attribute>>,
                  "Use an unqualified value type as the attribute key");
    static_assert(std::is_copy_constructible_v<Attribute>,
                  "Attributes must be copy constructible");
  }

  UndoLog &undo_;
  std::unordered_map<std::type_index, std::any> attributes_;
};

// Owns bindings at stable addresses, independently of scope lifetimes.
// Only this store constructs and destroys them. Creation is journaled
// before attributes or references are added, so rollback removes those
// later changes first. Committed bindings live until the store is destroyed.
// The journal must outlive the store and pending actions must be settled before it is destroyed.
class BindingsStore {
public:
  explicit BindingsStore(UndoLog &undo) : undo_(undo) {}
  ~BindingsStore() { assert(undo_.empty()); }
  BindingsStore(const BindingsStore &) = delete;
  BindingsStore &operator=(const BindingsStore &) = delete;

  Bindings *make() {
    std::unique_ptr<Bindings> owned(new Bindings(undo_));
    Bindings *result = owned.get();
    undo_.append(bindings_, std::move(owned));
    return result;
  }

private:
  UndoLog &undo_;
  std::vector<std::unique_ptr<Bindings>> bindings_;
};

#endif
