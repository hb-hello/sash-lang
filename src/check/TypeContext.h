#ifndef SASH_TYPE_CONTEXT_H
#define SASH_TYPE_CONTEXT_H

#include "ProgramElem.h"
#include "Scope.h"
#include "Symbol.h"
#include "Type.h"

#include <ostream>
#include <string>
#include <utility>

using namespace std;

class CompoundStmt;

/*
 * State threaded through typeCheck: the checker's environment. It owns the
 * types (TypeStore), the symbols (SymbolStore) and the stack of open scopes,
 * which points into the symbols, and adds sash's naming rules (declare,
 * lookup) and error reporting.
 *
 * Where the checker is needs no state of its own: the scope stack has it.
 * The innermost DEFINITION scope's owner is the fun or cmd being checked
 * (its symbol gives the return type and whether it is a command), a LOOP
 * scope before it means a loop, and the current scope's kind says whether a
 * definition may appear here. The queries over that live with the checks
 * that use them, in TypeCheck.C. Entering a definition raises the type
 * level (types().enterLevel()) before its parameter types are made, and the
 * level is restored after its scope is exited.
 *
 * The AST refers to symbols, and symbols to types, so a TypeContext must
 * outlive every use of a checked program, evaluation included.
 * checkContext() is the one that lives that long.
 *
 * After a check, the open scopes are only the outermost ones, BUILTINS and
 * GLOBAL, so a later input can be checked against the same context. That
 * holds after a failed check too, as long as scopes and levels are entered
 * through ScopeStack::Guard and TypeStore::LevelGuard, which close them as
 * the error is thrown. What a failed check declared in GLOBAL, and the type
 * bindings it made, do stay.
 */
class TypeContext {
private:
  UndoLog undo_;
  TypeStore types_{undo_};
  SymbolStore symbols_;
  ScopeStack<SymInfo> scopes_;
  bool alwaysReturns_ = false;

public:
  // Opens the BUILTINS scope, declares the built-ins in it (declareBuiltins
  // in Builtins.h), then opens the GLOBAL scope.
  TypeContext();
  TypeContext(const TypeContext &) = delete;
  TypeContext &operator=(const TypeContext &) = delete;

  // Shared journal; currently only TypeStore mutations participate.
  UndoLog &undoLog() { return undo_; }
  TypeStore &types() { return types_; }
  const TypeStore &types() const { return types_; }
  const SymbolStore &symbols() const { return symbols_; }
  // For entering and exiting scopes. Declare and look up names through the
  // members below, which apply sash's rules.
  ScopeStack<SymInfo> &scopes() { return scopes_; }
  const ScopeStack<SymInfo> &scopes() const { return scopes_; }

  // --- Names -------------------------------------------------------------
  // Declares name in the current scope as a new Sym built from name and
  // args, owned by symbols(), and returns it; nullptr, creating nothing,
  // if that scope already declares name:
  //    ctx.declare<VarInfo>(name, loc, type)
  template <class Sym, class... Args>
  Sym *declare(const string &name, Args &&...args) {
    if (scopes_.lookupLocal(name) != nullptr)
      return nullptr;
    Sym *sym = symbols_.make<Sym>(name, forward<Args>(args)...);
    sym->owner = scopes_.owner();
    scopes_.declare(name, sym);
    return sym;
  }
  // The visible declaration of name, or nullptr. (For the current scope
  // alone, use scopes().lookupLocal.) Lookup walks outward from
  // the current scope. Once it has left a DEFINITION scope, variables are
  // hidden until it reaches GLOBAL: a fun or cmd sees only its own
  // variables and the global ones. Functions and commands of every
  // enclosing scope stay visible. If hidden is given, it reports whether
  // name was skipped as such a hidden variable.
  SymInfo *lookup(const string &name, bool *hidden = nullptr) const;
  // The visible declaration of name if it is a Sym (VarInfo, FunInfo or
  // CmdInfo), else nullptr, also when name is visible as another kind:
  //    if (VarInfo *var = ctx.lookupAs<VarInfo>(name)) ...
  template <class Sym> Sym *lookupAs(const string &name) const {
    return dynamic_cast<Sym *>(lookup(name));
  }
  // Reserved names (the built-ins, in the outermost scope) cannot be
  // assigned, used as a parameter, or defined as a fun or cmd.
  bool isReserved(const string &name) const {
    return scopes_.lookupIn(0, name) != nullptr;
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

// Prints every symbol except the built-ins, in order of declaration, each
// with its kind, its type and the fun or cmd it belongs to, using one
// TypePrinter for all of them. Types are live: print after checking to see
// the final inferred types.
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
