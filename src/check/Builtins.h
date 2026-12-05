#ifndef SASH_BUILTINS_H
#define SASH_BUILTINS_H

#include "Type.h"

#include <vector>

using namespace std;

class ExprNode;
class CheckContext;

/*
 * Built-in checking rules, independent of names and attribute storage.
 * A built-in declaration can carry a pointer to these rules as an attribute.
 * Calls are checked like a fun, except that the two hooks below decide the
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
struct BuiltinChecks {
  virtual ~BuiltinChecks() = default;

  // The function type for this call: by default a fresh instance of the
  // scheme.
  virtual const Type *callType(const Scheme &scheme,
                               const vector<ExprNode *> &args,
                               CheckContext &ctx) const;

  // Checks beyond the types, after the arguments have been checked against
  // callType: by default none.
  virtual void checkArgs(const vector<ExprNode *> &, CheckContext &) const {}
};

// Declares every built-in in ctx's current scope, which must be BUILTINS,
// quantifying every type variable in each one's type. CheckContext's
// constructor calls this; nothing else needs to.
void declareBuiltins(CheckContext &ctx);

#endif
