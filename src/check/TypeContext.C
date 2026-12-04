#include "TypeContext.h"

#include "Ast.h"
#include "Builtins.h"

#include <stdexcept>

/*
 * Stubs: every function throws until it is written. The comments in each
 * say what it does, one step more detailed than TypeContext.h.
 */

namespace {

[[noreturn]] void notYet(const char *what) {
  throw logic_error(string(what) + " is not implemented yet");
}

} // namespace

TypeContext::TypeContext() {
  // Open BUILTINS, declare built-ins through declare(name), attaching
  // checker attributes to the returned Bindings, then open GLOBAL.
  // All owning stores are already constructed before this body runs.
  notYet("TypeContext::TypeContext");
}

Bindings *TypeContext::declare([[maybe_unused]] const string &name) {
  // Reject a duplicate in the current scope before allocating. Intern name
  // with symbols_.insert, allocate through bindings_.make, and publish the
  // association in the current scope. Persistent scope changes must be
  // journaled; temporary scopes must not leave callbacks to destroyed tables.
  notYet("TypeContext::declare");
}

Bindings *TypeContext::lookup([[maybe_unused]] const string &name,
                              [[maybe_unused]] bool *hidden) const {
  // Walk scopes from inner to outer, querying checker attributes to apply
  // the language's visibility rules. After crossing a DEFINITION boundary,
  // hide enclosing variables until GLOBAL, but keep functions and commands
  // visible. Report a skipped variable through hidden when provided.
  notYet("TypeContext::lookup");
}

void TypeContext::expect([[maybe_unused]] const Type *actual,
                         [[maybe_unused]] const Type *expected,
                         [[maybe_unused]] const SrcLoc &loc,
                         [[maybe_unused]] const string &what) {
  // If types_.unify(actual, expected) succeeds, return. Otherwise name both
  // types with typeStrings (one printer, so a shared variable has one name
  // in both) and error(loc, what + " has type " + actual + ", expected " +
  // expected). The types printed may already include bindings unify made
  // before the mismatch.
  notYet("TypeContext::expect");
}

void TypeContext::error([[maybe_unused]] const SrcLoc &loc,
                        [[maybe_unused]] const string &message) const {
  // Throw runtime_error("<line>:<column>: " + message). The driver catches
  // it and prints what() to stderr; checking stops at the first error.
  // ScopeStack::Guard and TypeStore::LevelGuard objects being unwound close
  // their scopes and levels on the way out.
  notYet("TypeContext::error");
}

void printSymbols([[maybe_unused]] ostream &out,
                  [[maybe_unused]] const TypeContext &ctx) {
  // Enumerate declarations, not interned names. Query their checker
  // attributes for kind, type/scheme, location, owner, and read-only status.
  // Use one TypePrinter for the dump so shared type variables share names.
  notYet("printSymbols");
}

TypeContext &checkContext() {
  // A function-local static: built on the first call (not before main, so
  // no static initialization order to worry about) and destroyed at exit.
  // Written out, not a stub: there is nothing more to it.
  static TypeContext ctx;
  return ctx;
}

void checkProgram([[maybe_unused]] CompoundStmt *program) {
  // Open an UndoLog::Transaction, run program->typeCheck(checkContext()),
  // then commit only after checking succeeds. The program's statements are
  // checked directly in GLOBAL: a CompoundStmt never opens a scope of its
  // own, and the root has no parent to open one for it. A type error
  // propagates to the caller (driver.cpp's run prints it); by then every
  // Guard has closed its scope, so the next input starts in GLOBAL again.
  notYet("checkProgram");
}
