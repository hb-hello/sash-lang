#ifndef SASH_CONTEXT_SCOPES_H
#define SASH_CONTEXT_SCOPES_H

#include "Bindings.h"
#include "Symbol.h"
#include "UndoLog.h"

#include <cassert>
#include <cstddef>
#include <memory>
#include <unordered_map>
#include <vector>

// One scope's associations. Both pointers are borrowed from owning stores.
// All symbol keys must come from the same SymbolStore. Iteration order is
// unspecified; this table does not retain declaration order.
class SymTab {
public:
  explicit SymTab(UndoLog &undo) : undo_(undo) {}
  SymTab(const SymTab &) = delete;
  SymTab &operator=(const SymTab &) = delete;
  SymTab(SymTab &&) noexcept = default;
  SymTab &operator=(SymTab &&) = delete;

  Bindings *lookup(const Symbol *symbol) const {
    auto found = entries_->find(symbol);
    return found == entries_->end() ? nullptr : found->second;
  }

  // False for a duplicate name; never replaces the existing bindings.
  bool insert(const Symbol *symbol, Bindings *bindings) {
    assert(symbol && bindings);
    if (lookup(symbol))
      return false;
    if (undo_.active()) {
      undo_.record(std::weak_ptr{entries_}, [symbol](auto &entries) noexcept {
        entries.erase(symbol);
      });
    }
    // If allocation throws, erasing the absent key is harmless. Any later
    // successful insertion receives its own undo action.
    return entries_->emplace(symbol, bindings).second;
  }

  // Replaces only an existing association. Earlier users keep their old
  // bindings. Observe the table weakly: its scope may exit before rollback.
  bool replace(const Symbol *symbol, Bindings *bindings) {
    assert(symbol && bindings);
    auto found = entries_->find(symbol);
    if (found == entries_->end())
      return false;
    if (undo_.active()) {
      undo_.record(std::weak_ptr{entries_},
                   [symbol, old = found->second](auto &entries) noexcept {
                     entries.find(symbol)->second = old;
                   });
    }
    found->second = bindings;
    return true;
  }

private:
  using Entries = std::unordered_map<const Symbol *, Bindings *>;
  UndoLog &undo_;
  // The table owns its storage; undo actions only observe it. Moving a
  // table preserves the target, and destroying it makes pending undo moot.
  std::shared_ptr<Entries> entries_ = std::make_shared<Entries>();
};

// Metadata used by the checker. ScopeStack stores it without interpreting
// it; language-specific visibility and placement rules stay in CheckContext.
enum class ScopeKind { GLOBAL, DEFINITION, BLOCK, LOOP };

// Owns the active tables, outermost first. Bindings survive a table's exit
// because BindingsStore owns them. The journal and borrowed stores must
// outlive the stack. Scope entry/exit is lexical (Guard); table insertion
// participates in rollback even if tables move or disappear beforehand.
class ScopeStack {
public:
  explicit ScopeStack(UndoLog &undo) : undo_(undo) {}
  ScopeStack(const ScopeStack &) = delete;
  ScopeStack &operator=(const ScopeStack &) = delete;

  // An omitted owner inherits the enclosing definition's bindings.
  void enter(ScopeKind kind, Bindings *owner = nullptr) {
    if (!owner && !scopes_.empty())
      owner = scopes_.back().owner;
    scopes_.push_back({kind, owner, SymTab(undo_)});
  }

  void exit() {
    assert(!scopes_.empty());
    scopes_.pop_back();
  }

  bool insert(const Symbol *symbol, Bindings *bindings) {
    assert(!scopes_.empty() && symbol && bindings);
    return scopes_.back().table.insert(symbol, bindings);
  }

  // Replace in the current scope only; never changes an enclosing scope.
  bool replace(const Symbol *symbol, Bindings *bindings) {
    assert(!scopes_.empty() && symbol && bindings);
    return scopes_.back().table.replace(symbol, bindings);
  }

  // Ordinary lexical lookup. Attribute lookup happens only after choosing
  // these bindings; absent attributes do not fall back to an outer name.
  Bindings *lookup(const Symbol *symbol) const {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope)
      if (Bindings *bindings = scope->table.lookup(symbol))
        return bindings;
    return nullptr;
  }

  Bindings *lookupLocal(const Symbol *symbol) const {
    return scopes_.empty() ? nullptr : scopes_.back().table.lookup(symbol);
  }

  Bindings *lookupIn(std::size_t index, const Symbol *symbol) const {
    assert(index < scopes_.size());
    return scopes_[index].table.lookup(symbol);
  }

  std::size_t depth() const { return scopes_.size(); }
  ScopeKind kind() const {
    assert(!scopes_.empty());
    return scopes_.back().kind;
  }
  ScopeKind kind(std::size_t index) const {
    assert(index < scopes_.size());
    return scopes_[index].kind;
  }
  Bindings *owner() const {
    assert(!scopes_.empty());
    return scopes_.back().owner;
  }

  // Lexically nested guards must be destroyed in reverse construction order.
  class Guard {
  public:
    Guard(ScopeStack &stack, ScopeKind kind, Bindings *owner = nullptr)
        : stack_(stack), depth_(stack.depth()) {
      stack_.enter(kind, owner);
    }
    ~Guard() {
      assert(stack_.depth() == depth_ + 1);
      stack_.exit();
    }
    Guard(const Guard &) = delete;
    Guard &operator=(const Guard &) = delete;

  private:
    ScopeStack &stack_;
    std::size_t depth_;
  };

private:
  struct Scope {
    ScopeKind kind;
    Bindings *owner;
    SymTab table;
  };

  UndoLog &undo_;
  std::vector<Scope> scopes_;
};

#endif
