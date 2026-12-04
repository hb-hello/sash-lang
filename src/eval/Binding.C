#include "Binding.h"

#include <stdexcept>

/*
 * Both functions are written out rather than stubbed: there is no logic in
 * them beyond what Binding.h says.
 *
 * Who calls make, all in TypeCheck.C, right after the matching
 * ctx.declare<...> (the owner is always the enclosing definition's binding,
 * i.e. sym->owner ? sym->owner->binding : nullptr):
 *   AssignStmt     first assignment to a name      VARIABLE
 *   FunDefStmt     each parameter                  VARIABLE
 *                  the fun itself, def = this      FUNCTION
 *                  (also on a redefinition: a new binding, which the
 *                  existing FunInfo then points to)
 *   CmdDefStmt     each parameter, and argv        VARIABLE
 *                  the cmd itself, def = this      COMMAND
 * and declareBuiltins (Builtins.C), once per built-in: BUILTIN, owner
 * nullptr.
 */

const Binding *BindingStore::make(Binding::Kind kind, string name,
                                  const Binding *owner, const DefStmt *def)
{
   // A definition is exactly what FUNCTION and COMMAND have; catching a
   // mismatch here is cheaper than finding it while running.
   bool needsDef = kind == Binding::FUNCTION || kind == Binding::COMMAND;
   if (needsDef != (def != nullptr))
      throw logic_error("BindingStore::make: '" + name + "' "
                        + (needsDef ? "needs" : "cannot have")
                        + " a definition");

   // Binding's constructor is private and make_unique is not a friend, so
   // `new` it here and hand it to a unique_ptr at once.
   unique_ptr<Binding> owned(new Binding(kind, move(name), owner, def));
   const Binding *binding = owned.get();
   bindings_.push_back(move(owned));
   return binding;
}

BindingStore &bindings()
{
   // A function-local static, like checkContext(): built on the first call,
   // destroyed at exit.
   static BindingStore store;
   return store;
}
