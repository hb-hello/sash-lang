#ifndef SASH_SCOPE_H
#define SASH_SCOPE_H

#include "SymTab.h"

#include <string>
#include <vector>

using namespace std;

/*
 * The scopes open while checking, as a stack: the innermost scope is the
 * last one entered, and exiting a scope discards its table. Nothing here
 * outlives checking except what stays open, the outermost scopes.
 *
 * Like SymTab, the stack is generic in Entry and never looks inside an
 * entry: it keeps non-owning pointers, so the client owns every entry and
 * must keep it alive at least as long as its scope. Which entries a lookup
 * may see is the client's rule; the stack only gives access to each scope.
 */

enum class ScopeKind {
   BUILTINS,      // the outermost scope; holds the built-in functions only
   GLOBAL,        // the program's top level
   DEFINITION,    // the parameters and body of one fun or cmd
   BLOCK,         // a then or else body
   LOOP,          // a while body: like BLOCK, and break and continue are
                  // allowed inside it (also in blocks nested in it)
};

// Only GLOBAL and DEFINITION get special treatment (where a definition may
// appear, which variables are hidden), and only LOOP marks a loop. To ask
// "is this some block", test for neither GLOBAL nor DEFINITION, not for
// BLOCK, which would miss while bodies.

template<class Entry>
class ScopeStack {
 private:
   struct Scope {
      ScopeKind kind;
      Entry *owner;           // the entry this scope belongs to, or nullptr
      SymTab<Entry> table;
   };
   vector<Scope> scopes_;     // innermost last

 public:
   // Enters a new innermost scope. owner is the entry whose definition the
   // scope holds (for DEFINITION); if nullptr, the scope has the same owner
   // as the one it is entered in.
   void enter(ScopeKind kind, Entry *owner = nullptr) {
      if (owner == nullptr && !scopes_.empty())
         owner = scopes_.back().owner;
      scopes_.push_back(Scope{kind, owner, {}});
   }

   // Discards the innermost scope and its table, but not its entries.
   void exit() { scopes_.pop_back(); }

   // Declares name in the innermost scope. False means that scope already
   // has a declaration of name.
   bool declare(const string &name, Entry *entry) {
      return scopes_.back().table.insert(name, entry);
   }

   // A declaration of name in the innermost scope only, or nullptr.
   Entry *lookupLocal(const string &name) const {
      return scopes_.back().table.lookup(name);
   }

   // The innermost scope.
   ScopeKind kind() const { return scopes_.back().kind; }
   Entry *owner() const { return scopes_.back().owner; }

   // Scope i, counting from the outermost (0) to the innermost
   // (depth() - 1), for lookups that walk outward.
   size_t depth() const { return scopes_.size(); }
   ScopeKind kind(size_t i) const { return scopes_[i].kind; }
   Entry *lookupIn(size_t i, const string &name) const {
      return scopes_[i].table.lookup(name);
   }

   // Keeps a scope open for as long as the guard exists: entered when the
   // guard is made, exited when it is destroyed, also when an error is
   // thrown out of the scope, so a failed check never leaves scopes open.
   // Every scope that closes during checking is entered through one; only
   // the scopes that stay open for the stack's whole life (BUILTINS,
   // GLOBAL) use enter() directly.
   //    {
   //       ScopeStack<SymInfo>::Guard scope(ctx.scopes(), ScopeKind::BLOCK);
   //       body->typeCheck(ctx);
   //    }
   class Guard {
    private:
      ScopeStack &stack_;

    public:
      Guard(ScopeStack &stack, ScopeKind kind, Entry *owner = nullptr)
         : stack_(stack) { stack_.enter(kind, owner); }
      ~Guard() { stack_.exit(); }
      Guard(const Guard &) = delete;
      Guard &operator=(const Guard &) = delete;
   };
};

#endif
