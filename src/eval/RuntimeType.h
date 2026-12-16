#ifndef SASH_RUNTIME_TYPE_H
#define SASH_RUNTIME_TYPE_H

#include "Type.h"

#include <unordered_map>

// Per-invocation substitutions, independent of the checker's shared types.
// Keep the whole shape: empty containers cannot reveal their element types,
// and nested calls may need those types to construct an empty concat result.
struct RuntimeType {
  Type::Kind kind;
  std::vector<RuntimeType> args;
};
using RuntimeTypes = std::unordered_map<const Type *, RuntimeType>;

inline RuntimeType runtimeType(const Type *type, const RuntimeTypes &types) {
  type = resolve(type);
  if (auto found = types.find(type); found != types.end())
    return found->second;
  RuntimeType result{type->kind, {}};
  for (const auto *arg : type->args)
    result.args.push_back(runtimeType(arg, types));
  return result;
}

inline void bindRuntimeType(const Type *formal, const RuntimeType &actual,
                            RuntimeTypes &types) {
  formal = resolve(formal);
  if (formal->kind == Type::VAR) {
    types.insert_or_assign(formal, actual);
  } else if (formal->kind == actual.kind) {
    for (std::size_t i = 0; i < formal->args.size(); ++i)
      bindRuntimeType(formal->args[i], actual.args[i], types);
  }
}

// As above, but walks the checked call type alongside the formal one and
// builds a RuntimeType only where the formal has a variable. A monomorphic
// formal binds nothing and allocates nothing.
inline void bindRuntimeType(const Type *formal, const Type *actual,
                            const RuntimeTypes &callerTypes,
                            RuntimeTypes &types) {
  formal = resolve(formal);
  if (formal->kind == Type::VAR) {
    types.insert_or_assign(formal, runtimeType(actual, callerTypes));
    return;
  }
  actual = resolve(actual);
  if (auto found = callerTypes.find(actual); found != callerTypes.end()) {
    bindRuntimeType(formal, found->second, types);
  } else if (formal->kind == actual->kind) {
    for (std::size_t i = 0; i < formal->args.size(); ++i)
      bindRuntimeType(formal->args[i], actual->args[i], callerTypes, types);
  }
}

#endif
