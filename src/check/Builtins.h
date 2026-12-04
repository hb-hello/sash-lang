#ifndef SASH_BUILTINS_H
#define SASH_BUILTINS_H

#include "Symbol.h"

#include <vector>

using namespace std;

class ExprNode;
class TypeContext;

/*
 * The built-in functions. Each is a BuiltinInfo declared in the BUILTINS
 * scope, so lookup treats it like any other function. A call to one is
 * checked like a call to a fun, except that the two hooks below decide the
 * call's function type and add checks of their own.
 *
 * Every rule specific to one built-in lives in an override in Builtins.C,
 * next to that built-in's declaration; the checker only calls the hooks:
 *
 *   push, pop, insert, remove   checkArgs: the first argument must be a
 *                               writable variable, because the function
 *                               changes its container
 *   get                         callType: the literal position 0 or 1
 *                               picks the result type
 */
struct BuiltinInfo : FunInfo {
   using FunInfo::FunInfo;

   // The function type for this call: by default a fresh instance of the
   // scheme.
   virtual const Type *callType(const vector<ExprNode *> &args,
                                TypeContext &ctx) const;

   // Checks beyond the types, after the arguments have been checked against
   // callType: by default none.
   virtual void checkArgs(const vector<ExprNode *> &, TypeContext &) const {}
};

// Declares every built-in in ctx's current scope, which must be BUILTINS,
// quantifying every type variable in each one's type. TypeContext's
// constructor calls this; nothing else needs to.
void declareBuiltins(TypeContext &ctx);

#endif
