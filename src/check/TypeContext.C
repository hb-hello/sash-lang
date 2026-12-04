#include "TypeContext.h"

#include "Ast.h"
#include "Builtins.h"

#include <stdexcept>

/*
 * Stubs: every function throws until it is written. The comments in each
 * say what it does, one step more detailed than TypeContext.h.
 */

namespace {

[[noreturn]] void notYet(const char *what)
{
   throw logic_error(string(what) + " is not implemented yet");
}

} // namespace

TypeContext::TypeContext()
{
   // 1. scopes_.enter(ScopeKind::BUILTINS) directly, not through a Guard:
   //    this scope stays open as long as the context.
   // 2. declareBuiltins(*this): each built-in is made with
   //    declare<...>(name, ...) while BUILTINS is the current scope, so it
   //    lands there with owner nullptr. isReserved then finds exactly these
   //    names in scope 0.
   // 3. scopes_.enter(ScopeKind::GLOBAL), also directly. Every program is
   //    checked with this as its outermost scope of its own.
   // types_ and symbols_ are already constructed by now (they are declared
   // before scopes_), so declareBuiltins can use them.
   notYet("TypeContext::TypeContext");
}

SymInfo *TypeContext::lookup([[maybe_unused]] const string &name,
                             [[maybe_unused]] bool *hidden) const
{
   // Set *hidden = false if hidden is given. Then walk i from
   // scopes_.depth() - 1 down to 0, with a flag `crossed`, false at first,
   // saying whether a DEFINITION scope has already been left behind:
   //   - sym = scopes_.lookupIn(i, name). If there is one:
   //       if crossed, scope i is not GLOBAL, and sym is a VarInfo, it is a
   //       variable of an enclosing fun, cmd or block outside the current
   //       definition: set *hidden = true and keep walking (an outer
   //       declaration of the same name may still be visible);
   //       otherwise return sym.
   //   - After looking in scope i, if its kind is DEFINITION, set crossed:
   //     every scope further out belongs to an enclosing definition or
   //     block. (Set after the lookup, so the definition's own parameters,
   //     declared in that scope, stay visible.)
   // Nothing found: nullptr. BUILTINS holds only functions, so the rule
   // never hides anything there.
   notYet("TypeContext::lookup");
}

void TypeContext::expect([[maybe_unused]] const Type *actual,
                         [[maybe_unused]] const Type *expected,
                         [[maybe_unused]] const SrcLoc &loc,
                         [[maybe_unused]] const string &what)
{
   // If types_.unify(actual, expected) succeeds, return. Otherwise name both
   // types with typeStrings (one printer, so a shared variable has one name
   // in both) and error(loc, what + " has type " + actual + ", expected " +
   // expected). The types printed may already include bindings unify made
   // before the mismatch.
   notYet("TypeContext::expect");
}

void TypeContext::error([[maybe_unused]] const SrcLoc &loc,
                        [[maybe_unused]] const string &message) const
{
   // Throw runtime_error("<line>:<column>: " + message). The driver catches
   // it and prints what() to stderr; checking stops at the first error.
   // ScopeStack::Guard and TypeStore::LevelGuard objects being unwound close
   // their scopes and levels on the way out.
   notYet("TypeContext::error");
}

void printSymbols([[maybe_unused]] ostream &out,
                  [[maybe_unused]] const TypeContext &ctx)
{
   // One TypePrinter for the whole dump. For each symbol in
   // ctx.symbols().all(), in order of declaration:
   //   - skip it if it is a built-in: owner is nullptr and
   //     ctx.isReserved(name) (BUILTINS stays open, so this works after
   //     checking);
   //   - print its kind (kindName), its name, and its type: VarInfo::type,
   //     CmdInfo::type, or FunInfo::scheme.type(), which after checking is
   //     the generalized type;
   //   - then where it belongs: "global" if owner is nullptr, else the
   //     owner's name. Nested definitions show the innermost one.
   // A variable that is readOnly (argv) is marked as such.
   notYet("printSymbols");
}

TypeContext &checkContext()
{
   // A function-local static: built on the first call (not before main, so
   // no static initialization order to worry about) and destroyed at exit.
   // Written out, not a stub: there is nothing more to it.
   static TypeContext ctx;
   return ctx;
}

void checkProgram([[maybe_unused]] CompoundStmt *program)
{
   // program->typeCheck(checkContext()). The program's statements are
   // checked directly in GLOBAL: a CompoundStmt never opens a scope of its
   // own, and the root has no parent to open one for it. A type error
   // propagates to the caller (driver.cpp's run prints it); by then every
   // Guard has closed its scope, so the next input starts in GLOBAL again.
   notYet("checkProgram");
}
