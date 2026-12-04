#include "Type.h"

#include <stdexcept>

/*
 * Stubs: every function throws until it is written. The comments in each
 * say what it does, one step more detailed than Type.h.
 */

namespace {

[[noreturn]] void notYet(const char *what)
{
   throw logic_error(string(what) + " is not implemented yet");
}

} // namespace

// ---------------------------------------------------------------------------
// Resolving and printing

const Type *resolve([[maybe_unused]] const Type *type)
{
   // While type is a VAR with a binding, step to the binding; return the
   // first type that is not a bound variable (a constructor, or an unbound
   // VAR).
   //
   // No path compression (rewriting bindings to point straight at the end
   // of the chain): it would be safe now that unify never undoes a binding,
   // but chains stay short, so it is not worth the mutation.
   notYet("resolve");
}

string TypePrinter::varName([[maybe_unused]] const Type *var)
{
   // Look var->id up in names_. If it is there, return its name. Otherwise
   // give it the next name in order of appearance: 'a ... 'z for the first
   // 26, then 'a1 ... 'z1, 'a2, ... (letter n % 26, number n / 26 when
   // nonzero), record it in names_, and return it.
   notYet("TypePrinter::varName");
}

void TypePrinter::print([[maybe_unused]] ostream &out,
                        [[maybe_unused]] const Type *type)
{
   // Resolve type first, then by kind:
   //   VAR                varName(type)
   //   INT, BOOL, VOID    int, bool, void
   //   ZERO, ONE          0, 1 (only seen inside a cont whose flags are not
   //                      both known)
   //   CONT K V D S       resolve the flags D and S:
   //                        D = 0, S = 1   String
   //                        D = 0, S = 0   List(V)
   //                        D = 1, S = 0   Dict(K, V)
   //                        otherwise      cont(K, V, D, S)
   //   TUPLE A B          (A, B)
   //   FUN P1 .. Pn R     P1 * ... * Pn -> R, or () -> R with no parameters;
   //                      a parameter that is itself a FUN is parenthesized
   // Arguments are printed with this same printer, so a variable keeps one
   // name everywhere it appears.
   notYet("TypePrinter::print");
}

void printType([[maybe_unused]] ostream &out,
               [[maybe_unused]] const Type *type)
{
   // A fresh TypePrinter for this one type, so its variables are named from
   // 'a again.
   notYet("printType");
}

string typeString([[maybe_unused]] const Type *type)
{
   // printType into an ostringstream and return its text.
   notYet("typeString");
}

pair<string, string> typeStrings([[maybe_unused]] const Type *first,
                                 [[maybe_unused]] const Type *second)
{
   // One TypePrinter prints both into two ostringstreams, so a variable
   // that occurs in both has the same name in each: "'a -> int, expected
   // 'a -> bool" rather than both starting from 'a.
   notYet("typeStrings");
}

// ---------------------------------------------------------------------------
// Construction

TypeStore::TypeStore()
{
   // Make the five shared constants with make(): int_, bool_, void_, zero_
   // and one_. Every later use returns these same objects, so two INT types
   // are always the same pointer.
   notYet("TypeStore::TypeStore");
}

const Type *TypeStore::make([[maybe_unused]] Type::Kind kind,
                            [[maybe_unused]] vector<const Type *> args)
{
   // Create a Type of this kind and arguments with `new` (Type's constructor
   // is private, and make_unique is not a friend), wrap it in a unique_ptr
   // at once, push that onto types_, and return the raw pointer. id and
   // level stay 0: this is never used for variables.
   notYet("TypeStore::make");
}

const Type *TypeStore::freshVar()
{
   // Create an unbound VAR the same way as make(), with id nextVarId_++ (for
   // printing) and level level_ (the current definition depth, for
   // generalize).
   notYet("TypeStore::freshVar");
}

const Type *TypeStore::cont([[maybe_unused]] const Type *k,
                            [[maybe_unused]] const Type *v,
                            [[maybe_unused]] const Type *d,
                            [[maybe_unused]] const Type *s)
{
   // make(CONT, {k, v, d, s}). d and s are normally zero_, one_ or a fresh
   // variable.
   notYet("TypeStore::cont");
}

const Type *TypeStore::stringType()
{
   // cont(int_, int_, zero_, one_): keyed by int position, holding ints
   // (characters), not a dict, a string. A new CONT node each call; only
   // the five constants are shared.
   notYet("TypeStore::stringType");
}

const Type *TypeStore::listOf([[maybe_unused]] const Type *elem)
{
   // cont(int_, elem, zero_, zero_): keyed by int position, not a dict, not
   // a string.
   notYet("TypeStore::listOf");
}

const Type *TypeStore::dictOf([[maybe_unused]] const Type *key,
                              [[maybe_unused]] const Type *value)
{
   // cont(key, value, one_, zero_): a dict, not a string.
   notYet("TypeStore::dictOf");
}

const Type *TypeStore::tupleOf([[maybe_unused]] const Type *first,
                               [[maybe_unused]] const Type *second)
{
   // make(TUPLE, {first, second}).
   notYet("TypeStore::tupleOf");
}

const Type *TypeStore::funOf([[maybe_unused]] vector<const Type *> params,
                             [[maybe_unused]] const Type *result)
{
   // Append result to params and make(FUN, params): the result is always
   // the last argument, which is what Type::result() and arity() assume.
   notYet("TypeStore::funOf");
}

// ---------------------------------------------------------------------------
// Unification

void TypeStore::lowerLevels([[maybe_unused]] const Type *type,
                            [[maybe_unused]] int level)
{
   // Resolve type. If it is a VAR whose level is deeper than level, set its
   // level to level: it is now reachable from a type at that depth, so it
   // must not be generalized by any definition deeper than that. If it is a
   // constructor, recurse into each argument.
   notYet("TypeStore::lowerLevels");
}

bool TypeStore::unify([[maybe_unused]] const Type *a,
                      [[maybe_unused]] const Type *b)
{
   // 1. Resolve both. If they are the same pointer, they are already equal:
   //    true.
   // 2. If either is an unbound VAR (swap so it is a):
   //    - occurs check: if a occurs anywhere inside b, binding would make an
   //      infinite type ('a = List('a)): false. Needs a small recursive
   //      helper over resolved arguments.
   //    - lowerLevels(b, a->level), so b's variables are no deeper than the
   //      variable they are being bound to.
   //    - a->binding = b; true.
   // 3. Otherwise both are constructors: false unless they have the same
   //    kind and the same number of arguments; then unify the arguments
   //    pairwise, stopping at the first that fails.
   // Bindings made before a failure stay (see Type.h).
   notYet("TypeStore::unify");
}

// ---------------------------------------------------------------------------
// Schemes

const Type *TypeStore::copy(
   [[maybe_unused]] const Type *type,
   [[maybe_unused]] const vector<pair<const Type *, const Type *>> &subst)
{
   // Resolve type, then:
   //   VAR          its replacement in subst if it has one, else itself
   //                (a variable that is not quantified is shared)
   //   no args      itself (the constants, and nothing to replace inside)
   //   otherwise    copy each argument; if none changed, return type itself,
   //                else make() a new node of the same kind with the copies
   // Unchanged subtrees are shared rather than duplicated.
   notYet("TypeStore::copy");
}

const Type *TypeStore::instantiate([[maybe_unused]] const Scheme &scheme)
{
   // With no quantified variables, return scheme.type() itself. Otherwise
   // pair each quantified variable with a freshVar() (at the current level)
   // and return copy(scheme.type(), those pairs).
   notYet("TypeStore::instantiate");
}

Scheme TypeStore::generalize([[maybe_unused]] const Type *type) const
{
   // Walk the resolved type and collect, once each, every unbound VAR whose
   // level is greater than level_: created inside the definition just
   // finished and not bound into anything outside it. Return
   // Scheme(type, those variables). Called after the definition's
   // LevelGuard is gone, so level_ is the enclosing level.
   notYet("TypeStore::generalize");
}

Scheme TypeStore::generalizeAll([[maybe_unused]] const Type *type) const
{
   // Like generalize, but collect every unbound VAR whatever its level: a
   // built-in's type mentions only variables of its own. The collecting
   // walk can be shared with generalize, taking the level to compare
   // against (-1 here, so every level is deeper).
   notYet("TypeStore::generalizeAll");
}
