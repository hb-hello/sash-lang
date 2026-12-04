#ifndef SASH_TYPE_CONTEXT_H
#define SASH_TYPE_CONTEXT_H

#include "Bindings.h"
#include "ProgramElem.h"
#include "Scopes.h"
#include "Symbol.h"
#include "Type.h"

#include <ostream>
#include <string>
#include <utility>

using namespace std;

class CompoundStmt;

/*
 * Owns the checking session's journal, interned names, types, and bindings.
 * Scopes only borrow bindings; closing a scope does not destroy them.
 * Member order destroys scopes and bindings before their types and names,
 * and keeps the journal alive until all of its clients are destroyed.
 *
 * New bindings and attribute insertions participate in the shared journal.
 * Names are retained even after failed checks: interning is not a semantic
 * declaration. Committed bindings live for the entire context lifetime.
 *
 * AST/evaluator references borrow this storage. Their use and any active
 * transaction must finish before the context is destroyed. checkContext()
 * provides session-long ownership; raw pointers do not enforce that last
 * use at compile time. Runtime invocation storage belongs to EvalContext.
 *
 * Language-specific checking and visibility remain stubs in TypeContext.C.
 */
class TypeContext {
private:
  UndoLog undo_;
  SymbolStore symbols_;
  TypeStore types_{undo_};
  BindingsStore bindings_{undo_};
  ScopeStack scopes_{undo_};
  bool alwaysReturns_ = false;

public:
  // Opens the BUILTINS scope, declares the built-ins in it (declareBuiltins
  // in Builtins.h), then opens the GLOBAL scope.
  TypeContext();
  TypeContext(const TypeContext &) = delete;
  TypeContext &operator=(const TypeContext &) = delete;

  // Shared journal for type and binding mutations.

  // ensure all data structues for which undo actions are recorded - outlast the
  // transaction.
  UndoLog &undoLog() { return undo_; }
  TypeStore &types() { return types_; }
  const TypeStore &types() const { return types_; }
  SymbolStore &symbols() { return symbols_; }
  const SymbolStore &symbols() const { return symbols_; }
  BindingsStore &bindings() { return bindings_; }
  // For entering and exiting scopes. Declare and look up names through the
  // members below, which apply sash's rules.
  ScopeStack &scopes() { return scopes_; }
  const ScopeStack &scopes() const { return scopes_; }

  // --- Names -------------------------------------------------------------
  // Declares a name with a fresh, context-owned collection of attributes.
  // Returns nullptr if the current scope already declares it. Consumers
  // attach the attributes they need; this interface imposes no schema.
  // Publication in a surviving scope must participate in the transaction.
  Bindings *declare(const string &name);

  // Resolves the visible collection of attributes. Language-specific
  // visibility (including hidden enclosing variables) is checking policy.
  Bindings *lookup(const string &name, bool *hidden = nullptr) const;

  // Reserved names (the built-ins, in the outermost scope) cannot be
  // assigned, used as a parameter, or defined as a fun or cmd.
  bool isReserved(const string &name) const {
    const Symbol *symbol = symbols_.find(name);
    return symbol && scopes_.depth() != 0 &&
           scopes_.lookupIn(0, symbol) != nullptr;
  }

  // --- Returns -----------------------------------------------------------
  // Whether the statement just checked returns on every path through it.
  // Statement typeCheck returns void, so each statement reports this here
  // for the missing-return check; CompoundStmt resets it before each one.
  void setAlwaysReturns(bool value) { alwaysReturns_ = value; }
  bool alwaysReturns() const { return alwaysReturns_; }

  // --- Type Checks -------------------------------------------------------
  // types().unify, or a type error at loc naming both types.
  void expect(const Type *actual, const Type *expected, const SrcLoc &loc,
              const string &what);
  // Reports a type error at loc by throwing; driver.cpp prints the message.
  [[noreturn]] void error(const SrcLoc &loc, const string &message) const;
};

// Prints declarations and their checker attributes, excluding built-ins.
// Interned names alone carry no kind, type, or declaration information.
void printSymbols(ostream &out, const TypeContext &ctx);

// The context every program in this process is checked in: created on
// first use and kept until the process exits, so each interactive input is
// checked against everything checked before it, and its symbols and types
// stay alive while programs run.
TypeContext &checkContext();

// Checks program in checkContext(), against everything checked before it.
// A type error is thrown (TypeContext::error).
void checkProgram(CompoundStmt *program);

#endif
