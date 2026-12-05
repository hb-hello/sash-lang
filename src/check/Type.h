#ifndef SASH_TYPE_H
#define SASH_TYPE_H

#include "UndoLog.h"

#include <memory>
#include <ostream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace std;

/*
 * Types and type inference, and nothing else
 */

/*
 * Sash types are terms: a constructor applied to argument types, or a type
 * variable. Every compound type has the same shape, so unification is one
 * structural rule.
 *
 *   INT, BOOL, VOID       base types
 *   ZERO, ONE             the flag constants used by CONT
 *   CONT  K V D S         container: String = cont(int, int, 0, 1),
 *                         List(T) = cont(int, T, 0, 0),
 *                         Dict(K,V) = cont(K, V, 1, 0)
 *   TUPLE A B             a pair
 *   FUN   P1 ... Pn R     a function; the last argument is the result
 *   VAR                   a type variable
 *
 * A variable is bound by unification through its mutable `binding`, so a
 * `const Type *` (what ExprNode::check returns) still takes part in inference.
 * Always look at a type through resolve().
 */
class Type {
public:
  enum Kind { VAR, INT, BOOL, VOID, ZERO, ONE, CONT, TUPLE, FUN };

  // Every kind. Each field below is meaningful only for the kinds it names
  // and left at its default otherwise. INT, BOOL, VOID, ZERO and ONE use
  // kind alone; TypeStore makes one of each and shares it.
  const Kind kind;

  // CONT, TUPLE, FUN: the argument types, in the order listed above (CONT
  // has 4, TUPLE 2, FUN its parameters and then its result). Empty for
  // every other kind.
  const vector<const Type *> args;

  // VAR: a unique number, used only to name the variable when printing.
  const int id;

  // VAR: the type this variable has been unified with, or nullptr while
  // it is unbound. Set by TypeStore::unify; restored on transaction rollback.
  mutable const Type *binding = nullptr;

  // VAR: the TypeStore level at which the variable was created, lowered by
  // unify when the variable is bound into a type of an enclosing
  // definition. Generalization quantifies variables deeper than the
  // definition being generalized.
  mutable int level = 0;

  // VAR: kinds this variable must never be bound to, such as VOID for a
  // type used as a value. Added by TypeStore::forbidKind and enforced by
  // unify; restored on transaction rollback. Only meaningful while the
  // variable is unbound.
  mutable unordered_set<Kind> forbiddenKinds;

  Type(const Type &) = delete;
  Type &operator=(const Type &) = delete;

private:
  // Only TypeStore creates types, and it owns every one it creates.
  friend class TypeStore;
  Type(Kind k, vector<const Type *> a = {}, int i = 0, int lvl = 0)
      : kind(k), args(move(a)), id(i), level(lvl) {}

public:
  // Resolve this type and its container flags; unknown flags return false.
  bool isStr() const;
  bool isList() const;
  bool isDict() const;

  // FUN accessors; arity() is 0 for every other kind.
  bool isFun() const { return kind == FUN; }
  unsigned arity() const { return kind == FUN ? args.size() - 1 : 0; }
  const Type *param(unsigned i) const { return args[i]; }
  const Type *result() const { return args.back(); }
};

// Tests this node directly, without following bindings.
bool isUnbound(const Type *type);

// Follows variable bindings to the representative type.
const Type *resolve(const Type *type);

// Prints String, List(T) and Dict(K,V) for containers whose flags are
// known; type variables print as 'a, 'b, ... in order of appearance. One
// printer names variables consistently across everything it prints.
class TypePrinter {
private:
  vector<pair<int, string>> names_; // variable id -> name
  string varName(const Type *var);

public:
  void print(ostream &out, const Type *type);
};

void printType(ostream &out, const Type *type);
string typeString(const Type *type);
// Both types with one shared variable naming, for messages comparing them.
pair<string, string> typeStrings(const Type *first, const Type *second);

// A function's type together with the variables allowed to vary between
// calls. For an identity function, the scheme is "for any a, a -> a".
// Instantiation gives each call a fresh a, keeping parameter and result
// connected within that call without connecting different calls.
//
// A scheme that quantifies the wrong variables is unsound, so only two
// things make one: monomorphic(), which quantifies nothing and is always
// safe, and TypeStore's generalize() and generalizeAll(). Schemes can be
// copied and assigned, but not changed.
class Scheme {
private:
  const Type *type_;
  vector<const Type *> vars_;

  friend class TypeStore;
  Scheme(const Type *type, vector<const Type *> vars)
      : type_(type), vars_(move(vars)) {}

public:
  static Scheme monomorphic(const Type *type) { return {type, {}}; }

  // The type before instantiation, for printing a function's type.
  // Everything else goes through TypeStore::instantiate.
  const Type *type() const { return type_; }
};

/*
 * Owns every Type and performs inference over them: construction,
 * unification, instantiation and generalization.
 *
 * Levels: every fresh variable records the current level. The checker
 * raises the level for the body of each fun or cmd (enterLevel) and lowers
 * it afterwards, so generalize() can tell the variables created for that
 * definition from those shared with the enclosing code.
 */
class TypeStore {
private:
  UndoLog &undo_;
  vector<unique_ptr<Type>> types_; // owns every Type
  int nextVarId_ = 0;
  int level_ = 0;

  const Type *int_, *bool_, *void_, *zero_, *one_;

  void lowerLevels(const Type *type, int level);

  const Type *make(Type::Kind kind, vector<const Type *> args = {}, int id = 0,
                   int lvl = 0);
  // Copy while substituting selected variables, not duplicating everything.
  // For example, replacing a with b in a -> List(a) gives b -> List(b).
  // Variables absent from subst stay shared, as do constants and unchanged
  // compound nodes. Only compound nodes with changed arguments are rebuilt.
  // Used by instantiate; generalization collects variables without copying.
  const Type *copy(const Type *type,
                   const vector<pair<const Type *, const Type *>> &subst);

public:
  // Construct while undo is idle. It must outlive this store, and any
  // transaction using the store must close before the store is destroyed.
  explicit TypeStore(UndoLog &undo);
  TypeStore(const TypeStore &) = delete;
  TypeStore &operator=(const TypeStore &) = delete;

  // --- Construction ------------------------------------------------------
  const Type *intType() const { return int_; }
  const Type *boolType() const { return bool_; }
  const Type *voidType() const { return void_; }
  const Type *zero() const { return zero_; }
  const Type *one() const { return one_; }
  const Type *freshVar();
  const Type *cont(const Type *k, const Type *v, const Type *d, const Type *s);
  const Type *stringType();
  const Type *listOf(const Type *elem);
  const Type *dictOf(const Type *key, const Type *value);
  const Type *tupleOf(const Type *first, const Type *second);
  const Type *funOf(vector<const Type *> params, const Type *result);

  // --- Levels ------------------------------------------------------------
  void enterLevel() { ++level_; }
  void exitLevel() { --level_; }
  int level() const { return level_; }

  // --- Inference ---------------------------------------------------------
  // Propagate type constraints across assignments, operations, definition
  // parameters/returns, call arguments/results, and other expressions.
  // Makes a and b equal by binding unknown variables and matching compound
  // types structurally; false means the constraints are incompatible.
  // A failed unification is not undone immediately: earlier changes remain
  // available for diagnostics. Rolling back the shared transaction undoes
  // them together with earlier successful unifications and allocations.
  // Without an active transaction, changes are permanent. Binding a
  // variable to a kind it forbids fails; binding it to another variable
  // passes its forbidden kinds on to that variable.
  bool unify(const Type *a, const Type *b);
  // Constrains type never to resolve to kind; kind is not VAR. A known type
  // is checked now. An unbound variable records the kind, so unify enforces
  // it when the variable is bound later. Only the outermost kind counts:
  // forbidding VOID on List(a) says nothing about a. False on a violation.
  bool forbidKind(const Type *type, Type::Kind kind);
  // Obtain the type for one function call (including built-in functions).
  // Replace each quantified variable with a fresh variable at the current
  // level, consistently throughout the type. Other variables stay shared.
  const Type *instantiate(const Scheme &scheme);
  // Build a function definition's scheme after checking its body and
  // leaving its LevelGuard. Collect unbound variables deeper than the
  // current level: these may vary independently between calls. Variables
  // shared with enclosing code stay unquantified.
  Scheme generalize(const Type *type) const;
  // Build a scheme for a built-in's declared type. Quantify every unbound
  // variable, regardless of level, because those variables belong solely
  // to that built-in declaration. Not for definitions sharing outer types.
  Scheme generalizeAll(const Type *type) const;

  // Raises the type level for as long as the guard exists, as
  // ScopeStack::Guard does a scope: entered when made, exited when
  // destroyed, also when an error is thrown. Every definition's level is
  // raised through one. A definition generalizes its type at the outer
  // level, so generalize after the guard is gone:
  //    {
  //       TypeStore::LevelGuard level(ctx.types());
  //       ... parameter types, declaration, body ...
  //    }
  //    fn->scheme = ctx.types().generalize(type);
  class LevelGuard {
  private:
    TypeStore &types_;

  public:
    explicit LevelGuard(TypeStore &types) : types_(types) {
      types_.enterLevel();
    }
    ~LevelGuard() { types_.exitLevel(); }
    LevelGuard(const LevelGuard &) = delete;
    LevelGuard &operator=(const LevelGuard &) = delete;
  };
};

#endif
