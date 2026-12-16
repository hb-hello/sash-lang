#include "EvalHelpers.h"

#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"
#include "CmdFinder.h"
#include "EvalContext.h"
#include "ValueOps.h"

#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <utility>

#include <unistd.h>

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
             const Type *callType) {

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
  std::optional<ValueType> resultType;
  if (callType) {
    static const RuntimeTypes empty;
    const auto &callerTypes = ctx.callStack().empty()
        ? empty : ctx.callStack().back()->types;
    // Native code never reads its frame's types, only the result's container
    // tag. A source body reads only bindings for its own type variables.
    if (!builtin) {
      bindRuntimeType(bindings->get<Scheme>()->type(), callType, callerTypes,
                      frame.types);
    } else if (const auto result =
                   runtimeType(resolve(callType)->result(), callerTypes);
               result.kind == Type::CONT) {
      if (result.args[3].kind == Type::ONE)
        resultType = STRING_VALUE;
      else if (result.args[2].kind == Type::ONE)
        resultType = DICT_VALUE;
      else if (result.args[2].kind == Type::ZERO &&
               result.args[3].kind == Type::ZERO)
        resultType = LIST_VALUE;
    }
  }
  // The checker allocates parameters first, in declaration order.
  for (std::size_t i = 0; i < arguments.size(); ++i)
    frame.vals[i] = arguments[i]->eval(ctx);

  if (builtin) {
    const VarExpr *target = nullptr;
    Value *borrowedSlot = nullptr;
    if (builtin->mutatesFirst) {
      assert(!arguments.empty());
      target = dynamic_cast<const VarExpr *>(arguments[0].get());
      assert(target && target->bindings());
      const auto offset = target->bindings()->get<Offset>()->offset;
      Value &slot = offset >= 0
          ? ctx.globals().at(static_cast<std::size_t>(offset))
          : ctx.callStack().back()->vals[static_cast<std::size_t>(-(offset + 1))];
      // The first argument has already been evaluated. Later arguments may
      // have changed its variable, in which case retain that old value copy.
      // Otherwise transfer the slot's ownership to the prepared argument so
      // a unique container does not look shared merely because of this call.
      if (slot.type() == frame.vals[0].type() &&
          slot.payload() == frame.vals[0].payload()) {
        borrowedSlot = &slot;
        slot = Value{};
      }
    }
    Value result;
    try {
      EvalContext::CallGuard call(ctx, frame);
      result = builtin->eval(std::span<Value>(frame.vals.get(), arity), resultType);
    } catch (...) {
      if (borrowedSlot)
        *borrowedSlot = std::move(frame.vals[0]);
      throw;
    }
    if (builtin->mutatesFirst) {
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

int runCmdDef(EvalContext &ctx, const Bindings *bindings,
              std::vector<Value> args) {
  // Find the source definition and its checked frame size, as runDef does.
  const auto *source = bindings->get<ProgramElem *>();
  const auto *definition =
      source ? dynamic_cast<const CmdDefStmt *>(*source) : nullptr;
  const auto *size = bindings->get<FrameSize>();
  if (!definition || !size)
    throw std::logic_error("Command has no definition or frame size");
  const std::size_t arity = definition->arity();
  if (args.size() < arity || arity > size->size)
    throw std::logic_error("Too few arguments or frame size for command");

  // The checker allocates the named parameters first, in declaration order,
  // then the implicit argv. A parameter named argv is one of those first
  // slots and already holds its own word.
  AR frame(size->size);
  for (std::size_t i = 0; i < arity; ++i)
    frame.vals[i] = args[i];
  const auto *argvOffset = definition->argv()->bindings()->get<Offset>();
  assert(argvOffset && argvOffset->offset < 0);
  const auto argvIndex = static_cast<std::size_t>(-(argvOffset->offset + 1));
  if (argvIndex >= arity)
    frame.vals[argvIndex] = Value::list(std::move(args));

  return ctx.cmdRunner().runInChild([&]() -> int {
    ctx.setLastStatus(0); // only the commands this body runs count
    EvalContext::CallGuard call(ctx, frame);
    try {
      definition->body()->eval(ctx);
    } catch (ReturnValue &result) {
      return static_cast<int>(value_ops::asInt(result.value));
    }
    return ctx.lastStatus();
  });
}

bool isBuiltinCd(const CmdNode *cmd) {
  while (const auto *redirect = dynamic_cast<const FileRedirCmd *>(cmd))
    cmd = redirect->cmd();
  const auto *primitive = dynamic_cast<const PrimitiveCmd *>(cmd);
  const auto *name =
      primitive ? dynamic_cast<const VarExpr *>(primitive->head()) : nullptr;
  return name && !name->bindings() && name->name() == BUILTIN_CD;
}

int rejectForkedCd() {
  std::cerr << BUILTIN_CD << ": cannot run in a pipeline or background\n";
  return 1;
}

int runCd(const std::vector<Value> &words) {
  if (words.size() > 2) {
    std::cerr << BUILTIN_CD << ": too many arguments\n";
    return 1;
  }
  const char *home = std::getenv("HOME");
  const std::string dir = words.size() == 2 ? value_ops::asString(words[1])
                          : home            ? home
                                            : "";
  if (dir.empty()) {
    std::cerr << BUILTIN_CD << ": HOME not set\n";
    return 1;
  }
  if (chdir(dir.c_str()) < 0) {
    std::cerr << BUILTIN_CD << ": " << dir << ": " << std::strerror(errno)
              << '\n';
    return 1;
  }
  workingDirChanged();
  return 0;
}
