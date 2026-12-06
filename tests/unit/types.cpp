#include "Type.h"

#include <cassert>

int main() {
  UndoLog log;
  TypeStore types(log);
  assert(log.empty()); // Store constants are permanent, not journaled.
  log.rollback();
  const Type *voidType = types.voidType();
  const Type *intType = types.intType();

  // A known type is checked at once.
  assert(types.forbidKind(intType, Type::VOID));
  assert(!types.forbidKind(voidType, Type::VOID));

  // Only the outermost kind counts.
  assert(types.forbidKind(types.listOf(voidType), Type::VOID));

  // A variable records the kind, and unify enforces it later.
  {
    const Type *a = types.freshVar();
    assert(types.forbidKind(a, Type::VOID));
    assert(!types.unify(a, voidType));
    assert(types.unify(a, intType));
    // Bound now: checked through the binding.
    assert(!types.forbidKind(a, Type::INT));
  }

  // Binding a variable to another passes its forbidden kinds on.
  {
    const Type *a = types.freshVar();
    const Type *b = types.freshVar();
    assert(types.forbidKind(a, Type::VOID));
    assert(types.unify(a, b));
    assert(!types.unify(b, voidType));
    assert(!types.unify(a, voidType));
  }
  {
    const Type *a = types.freshVar();
    const Type *b = types.freshVar();
    assert(types.forbidKind(b, Type::VOID));
    assert(types.unify(a, b));
    assert(!types.unify(a, voidType));
  }

  // Rollback removes a constraint added inside the transaction.
  {
    const Type *a = types.freshVar();
    {
      log.commit();
      assert(types.forbidKind(a, Type::VOID));
      assert(!types.unify(a, voidType));
      log.rollback();
    }
    assert(a->forbiddenKinds.empty());
    assert(types.unify(a, voidType));
  }

  // A merged constraint is rolled back too.
  {
    const Type *a = types.freshVar();
    const Type *b = types.freshVar();
    assert(types.forbidKind(a, Type::VOID));
    {
      log.commit();
      assert(types.unify(a, b));
      assert(b->forbiddenKinds.count(Type::VOID));
      log.rollback();
    }
    assert(b->forbiddenKinds.empty());
    assert(types.unify(b, voidType));
  }

  // Instantiation keeps each quantified variable's constraints.
  {
    const Type *a = types.freshVar();
    assert(types.forbidKind(a, Type::VOID));
    Scheme scheme = types.generalizeAll(types.funOf({a}, a));
    const Type *fun = resolve(types.instantiate(scheme));
    assert(fun->param(0) != a);
    assert(!types.unify(fun->param(0), voidType));
    assert(types.unify(fun->param(0), intType));
    // The original is untouched by the instance's binding.
    assert(isUnbound(a));
  }
  log.commit();
}
