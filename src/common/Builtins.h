#ifndef SASH_BUILTINS_H
#define SASH_BUILTINS_H

#include "Type.h"

#include <string>
#include <optional>
#include <vector>

class ExprNode;

struct CheckResult {
  bool success;
  std::optional<std::string> message;
};

using BuiltinCheck = CheckResult (*)(TypeStore &types,
                                     const std::vector<ExprNode *> &args,
                                     const Type *callType);

// Called after arity and argument types have been checked. callType is the
// instantiated function type; checks may add journaled type constraints.
// A name without a registered check succeeds without additional work.
CheckResult checkBuiltin(const std::string &name, TypeStore &types,
                         const std::vector<ExprNode *> &args,
                         const Type *callType);

struct Builtin {
  std::string name;
  Scheme scheme;
};

// Construct fresh, fully quantified schemes owned by this session's store.
std::vector<Builtin> builtinSchemes(TypeStore &types);

#endif
