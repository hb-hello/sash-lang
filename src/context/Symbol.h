#ifndef SASH_CONTEXT_SYMBOL_H
#define SASH_CONTEXT_SYMBOL_H

#include <string>
#include <unordered_set>

// A name, independent of its declarations, attributes, and scopes.
// Interned symbols are accessed through const pointers into a SymbolStore.
using Symbol = std::string;

// Maintains names: the same spelling always returns the same Symbol within
// this store. Pointers stay valid until the store is destroyed; the store
// must outlive all scopes, bindings, and AST nodes that refer to its names.
class SymbolStore {
public:
  SymbolStore() = default;
  SymbolStore(const SymbolStore &) = delete;
  SymbolStore &operator=(const SymbolStore &) = delete;

  const Symbol *insert(const std::string &name) {
    return &*symbols_.insert(name).first;
  }

  // Query without interning an unknown name.
  const Symbol *find(const std::string &name) const {
    auto found = symbols_.find(name);
    return found == symbols_.end() ? nullptr : &*found;
  }

private:
  // Rehashing preserves element addresses. Names are never erased.
  std::unordered_set<Symbol> symbols_;
};

#endif
