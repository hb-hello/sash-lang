#ifndef SASH_EVAL_HELPERS_H
#define SASH_EVAL_HELPERS_H

#include "Value.h"

#include <memory>
#include <optional>
#include <vector>

class Bindings;
class EvalContext;
class ExprNode;

// Internal control flow: unwinds blocks to the nearest function invocation.
// The owning Value survives destruction of the callee's activation record.
struct ReturnValue {
  Value value;
};

// Assign a local or global slot. evaluateProgram owns global rollback.
void writeSlot(EvalContext &ctx, const Bindings *bindings, Value value);

// Evaluate arguments left-to-right into an unpushed AR, in the caller's
// context. Push the prepared AR only for execution of the source/native body.
// Builtin write-back happens after its call guard restores the caller.
Value runDef(EvalContext &ctx, const Bindings *bindings,
             const std::vector<std::unique_ptr<ExprNode>> &arguments,
             std::optional<ValueType> resultType = std::nullopt);

// Run a user-defined command with its already evaluated argument words. The
// frame is built here, in the caller's process: the named parameters take
// the first words, and argv (unless a parameter is named argv) the list of
// all of them. The body then runs in a child process, so its changes to
// variables stay private to it. Returns the status: the value of a return,
// otherwise that of the last command the body ran, or 0 if it ran none.
int runCmdDef(EvalContext &ctx, const Bindings *bindings,
              std::vector<Value> args);

#endif
