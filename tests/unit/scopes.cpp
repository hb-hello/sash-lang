#include "Scopes.h"

#include <cassert>
#include <stdexcept>

struct Number { int value; };

int main() {
  UndoLog log;
  SymbolStore symbols;
  BindingsStore bindings(log);
  ScopeStack scopes(log);
  const Symbol *x = symbols.insert("x");
  const Symbol *y = symbols.insert("y");
  assert(symbols.find("x") == x);
  assert(symbols.find("unknown") == nullptr);
  assert(scopes.lookup(x) == nullptr && scopes.lookupLocal(x) == nullptr);

  Bindings *outer = bindings.make();
  assert(outer->insert(Number{1}));
  scopes.enter(ScopeKind::GLOBAL);
  assert(scopes.insert(x, outer));
  assert(!scopes.insert(x, bindings.make()));
  assert(scopes.lookup(x) == outer && scopes.lookupIn(0, x) == outer);

  Bindings *inner = bindings.make();
  {
    ScopeStack::Guard definition(scopes, ScopeKind::DEFINITION, inner);
    assert(scopes.owner() == inner && scopes.kind() == ScopeKind::DEFINITION);
    assert(scopes.insert(x, inner));
    assert(scopes.lookup(x) == inner);
    assert(scopes.lookup(x)->get<Number>() == nullptr);
    {
      ScopeStack::Guard block(scopes, ScopeKind::BLOCK);
      assert(scopes.owner() == inner);
      assert(scopes.lookupLocal(x) == nullptr && scopes.lookup(x) == inner);
    }
  }
  assert(scopes.lookup(x) == outer);
  assert(inner->insert(Number{2})); // scope exit did not destroy bindings

  try {
    UndoLog::Transaction transaction(log);
    Bindings *added = bindings.make();
    assert(scopes.insert(y, added));
    // Force stack reallocations with pending undo records. Later scopes
    // can disappear before rollback, including reuse of the same depth.
    for (int i = 0; i < 1000; ++i) {
      scopes.enter(ScopeKind::BLOCK);
      assert(scopes.insert(x, added));
    }
    for (int i = 0; i < 1000; ++i)
      scopes.exit();
    {
      ScopeStack::Guard block(scopes, ScopeKind::BLOCK);
      assert(scopes.insert(x, added));
    }
    throw std::runtime_error("check failed");
  } catch (const std::runtime_error &) {
  }
  assert(scopes.depth() == 1);
  assert(scopes.lookup(y) == nullptr && scopes.lookup(x) == outer);

  {
    UndoLog::Transaction transaction(log);
    assert(!scopes.insert(x, inner));
    transaction.rollback();
  }
  assert(scopes.lookup(x) == outer);

  Bindings *committed;
  {
    UndoLog::Transaction transaction(log);
    committed = bindings.make();
    assert(scopes.insert(y, committed));
    transaction.commit();
  }
  assert(scopes.lookup(y) == committed);
  {
    UndoLog::Transaction transaction(log);
    assert(scopes.replace(x, inner));
    assert(scopes.replace(x, committed));
    assert(scopes.lookup(x) == committed);
    {
      ScopeStack::Guard block(scopes, ScopeKind::BLOCK);
      assert(!scopes.replace(x, outer)); // never replaces an outer entry
      assert(scopes.insert(x, outer));
      assert(scopes.replace(x, inner)); // scope exits before rollback
    }
  }
  assert(scopes.lookup(x) == outer);
  {
    UndoLog::Transaction transaction(log);
    assert(scopes.replace(x, inner));
    transaction.commit();
  }
  assert(scopes.lookup(x) == inner);
  scopes.exit();
  assert(scopes.depth() == 0 && scopes.lookup(y) == nullptr);
  assert(committed->insert(Number{3}));

  // SymTab handles rollback independently of ScopeStack, even after moving.
  {
    SymTab table(log);
    assert(table.insert(x, outer));
    UndoLog::Transaction transaction(log);
    assert(!table.insert(x, inner));
    assert(table.replace(x, inner));
    assert(table.insert(y, inner));
    SymTab moved(std::move(table));
    transaction.rollback();
    assert(moved.lookup(x) == outer && moved.lookup(y) == nullptr);
  }

  // The whole stack can disappear before rollback; no callbacks borrow it.
  {
    UndoLog::Transaction transaction(log);
    {
      ScopeStack temporary(log);
      temporary.enter(ScopeKind::GLOBAL);
      assert(temporary.insert(x, outer));
    }
    transaction.rollback();
  }
}
