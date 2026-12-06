#include "EvalHelpers.h"

#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"
#include "EvalContext.h"

#include <cassert>
#include <stdexcept>
#include <utility>

// Shared write-back for assignments and mutating builtin arguments.
// evaluateProgram snapshots globals once; individual writes need no journal.
void writeSlot(EvalContext &ctx, const Bindings *bindings, Value value) {
  assert(bindings && bindings->get<Offset>());
  const auto offset = bindings->get<Offset>()->offset;
  if (offset < 0) {
    assert(!ctx.callStack().empty() && ctx.callStack().back());
    // Local storage dies with the invocation before transaction rollback.
    ctx.callStack().back()->vals[static_cast<std::size_t>(-(offset + 1))] =
        std::move(value);
    return;
  }

  auto &globals = ctx.globals();
  const auto index = static_cast<std::size_t>(offset);
  // Slots may have gaps when an earlier top-level branch was skipped.
  if (index >= globals.size())
    globals.resize(index + 1);
  globals[index] = std::move(value);
}

Value runDef(EvalContext &ctx, const Bindings *bindings,
             const std::vector<std::unique_ptr<ExprNode>> &arguments,
             std::optional<ValueType> resultType) {

  const auto *builtin = bindings->get<BuiltinDef>();

  // Find the source or native definition and its checked frame size.
  const auto *source = bindings->get<ProgramElem *>();
  const auto *definition =
      source ? dynamic_cast<const FunDefStmt *>(*source) : nullptr;
  const auto *size = bindings->get<FrameSize>();
  if ((!definition && !builtin) || !size)
    throw std::logic_error("Function has no definition or frame size");
  const auto arity = bindings->get<Scheme>()->type()->arity();
  if (arguments.size() != arity || arity > size->size)
    throw std::logic_error("Wrong argument count or frame size for function");

  // Prepare the callee's storage without changing the active frame: argument
  // expressions, including nested calls, must still see the caller's locals.
  AR frame(size->size);
  // The checker allocates parameters first, in declaration order.
  for (std::size_t i = 0; i < arguments.size(); ++i)
    frame.vals[i] = arguments[i]->eval(ctx);

  if (builtin) {
    Value result;
    {
      EvalContext::CallGuard call(ctx, frame);
      result = builtin->eval(std::span<Value>(frame.vals.get(), arity), resultType);
    }
    if (builtin->mutatesFirst) {
      assert(!arguments.empty());
      const auto *target = dynamic_cast<const VarExpr *>(arguments[0].get());
      assert(target && target->bindings());
      writeSlot(ctx, target->bindings(), std::move(frame.vals[0]));
    }
    return result;
  }

  EvalContext::CallGuard call(ctx, frame);

  // evaluate the function def
  // call stack unwinds through CPP exceptions
  // returnvalue is caught and used
  try {
    definition->body()->eval(ctx);
  } catch (ReturnValue &result) {
    return std::move(result.value);
  }
  throw std::logic_error("Function completed without returning: " +
                         definition->name());
}
