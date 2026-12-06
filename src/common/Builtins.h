#ifndef SASH_BUILTINS_H
#define SASH_BUILTINS_H

#include "Attributes.h"
#include "Value.h"

#include <string>
#include <optional>
#include <span>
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

// Arguments are evaluated left-to-right before dispatch. The span borrows
// caller-owned storage. Mutating builtins
// replace args[0]; the evaluator must write it back to the original variable
// using its normal slot assignment. Failures leave args unchanged.
// Void builtins return Value{} as an ignored implementation placeholder.
// Empty concat needs its checked result's container tag; other calls can
// omit resultType. An unresolved empty concat reports a runtime error.
Value evalBuiltin(const std::string &name, std::span<Value> args,
                  std::optional<ValueType> resultType = std::nullopt);
bool builtinMutates(const std::string &name);

struct Builtin {
  std::string name;
  Scheme scheme;
  BuiltinDef definition;
};

// Construct fresh, fully quantified schemes owned by this session's store.
std::vector<Builtin> builtinSchemes(TypeStore &types);

#endif
