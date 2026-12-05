#include "Builtins.h"

#include "Ast.h"
#include "CheckContext.h"

#include <stdexcept>

/*
 * Stubs: every function throws until it is written. The comments in each
 * say what it does, one step more detailed than Builtins.h.
 *
 * declareBuiltins attaches schemes and checking rules as independent
 * attributes. Rules with special behavior override the hooks below.
 */

namespace {

[[noreturn]] void notYet(const char *what) {
  throw logic_error(string(what) + " is not implemented yet");
}

// push, pop, insert and remove change the container passed as their first
// argument, so that argument must be somewhere the change can be kept.
struct MutatingBuiltin : BuiltinChecks {
  void checkArgs([[maybe_unused]] const vector<ExprNode *> &args,
                 [[maybe_unused]] CheckContext &ctx) const override {
    // Called after the arguments were checked against callType, so
    // args[0] exists (the argument count was already right). It must be a
    // VarExpr that names a visible variable: ctx.lookup(its name) and query its variable attributes. Anything else (a literal, another call's result, a function
    // name) is an error "the first argument of '<name>' must be a
    // variable" at args[0]'s location. A variable that is readOnly (argv)
    // is an error "variable '<var>' is read-only".
    notYet("MutatingBuiltin::checkArgs");
  }
};

// get selects from a pair. Which component depends on the value of its
// second argument, which must therefore be known while checking.
struct GetBuiltin : BuiltinChecks {
  const Type *callType([[maybe_unused]] const Scheme &scheme,
                       [[maybe_unused]] const vector<ExprNode *> &args,
                       [[maybe_unused]] CheckContext &ctx) const override {
    // Make fresh variables A and B (ctx.types().freshVar()). With exactly
    // two arguments, args[1] must be a ValueExpr holding the integer 0 or
    // 1; anything else is an error "the position in 'get' must be the
    // literal 0 or 1" at args[1]'s location. Return the function type
    // (A, B) * int -> A for 0, -> B for 1. With another number of
    // arguments, do not inspect them and return (A, B) * int -> A, so the
    // caller reports the wrong count as usual.
    notYet("GetBuiltin::callType");
  }
};

} // namespace

const Type *
BuiltinChecks::callType([[maybe_unused]] const Scheme &scheme,
                      [[maybe_unused]] const vector<ExprNode *> &args,
                      [[maybe_unused]] CheckContext &ctx) const {
  // ctx.types().instantiate(scheme): fresh copies of the quantified
  // variables, so each call of a polymorphic built-in gets its own. The
  // arguments are not looked at.
  notYet("BuiltinChecks::callType");
}

void declareBuiltins([[maybe_unused]] CheckContext &ctx) {
  // For each built-in: build its type from ctx.types() with fresh
  // variables for every part left open, then declare it in the current
  // scope (BUILTINS) with ctx.declare(name). Attach the generalized scheme,
  // source location, and checking rules as attributes. Use BuiltinChecks
  // unless a specialized rule is noted. Below, cont(K,V,D,S) has a fresh
  // variable for every letter, and 0 is ctx.types().zero().
  //
  //   len      cont(K,V,D,S) -> int
  //   at       cont(K,V,D,S) * K -> V
  //   insert   cont(K,V,D,S) * K * V -> void       MutatingBuiltin
  //   remove   cont(K,V,D,S) * K -> V              MutatingBuiltin
  //   push     cont(K,V,0,S) * V -> void           MutatingBuiltin
  //   pop      cont(K,V,0,S) -> V                  MutatingBuiltin
  //   keys     Dict(K,V) -> List(K)
  //   vals     Dict(K,V) -> List(V)
  //   keyvals  Dict(K,V) -> List((K, V))
  //   concat   List(cont(K,V,D,S)) -> cont(K,V,D,S)
  //   sum      cont(K,int,D,0) -> int
  //   trim     String -> String
  //   get      (A, B) * int -> 'r                  GetBuiltin
  //
  // get's declared type only describes its shape (arity 2, a pair first);
  // its callType builds the real type for each call.
  notYet("declareBuiltins");
}
