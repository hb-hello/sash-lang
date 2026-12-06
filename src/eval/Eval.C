#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"
#include "EvalContext.h"
#include "Value.h"
#include "ValueOps.h"

#include <stdexcept>
#include <cassert>

EvalContext &evalContext() {
  static EvalContext context;
  return context;
}

/*
 * Interpreter entry-point. The driver calls this after checkProgram
 * for each script or complete interactive input.
 */
int evaluateProgram(CompoundStmt *program) {
  UndoLog &log = undoLog();
  try {
    if (!program)
      throw std::invalid_argument("Cannot evaluate a null program");
    program->eval(evalContext());
  } catch (...) {
    log.rollback();
    throw;
  }
  log.commit();
  // TODO: Return the last exit status once EvalContext tracks execution state.
  return 0;
}

// translate Literal into Value

Value ValueExpr::eval(EvalContext &) const {
  switch (value_.type()) {
  case Literal::INT_VALUE:
    return Value::integer(value_.integer());
  case Literal::STRING_VALUE:
    return Value::string(value_.stringValue());
  case Literal::BOOL_VALUE:
    return Value::boolean(value_.boolean());
  }
  throw logic_error("ValueExpr with an unknown value tag");
}

Value OpExpr::eval(EvalContext &ctx) const {
  namespace ops = value_ops;
  auto left = [&] { return args_[0]->eval(ctx); };
  auto right = [&] { return args_[1]->eval(ctx); };
  switch (op_) {
  case NEG:
    // A signed 61-bit input can be negated safely in int64_t. The factory
    // rejects the result when negating the minimum representable Value.
    return Value::integer(-ops::asInt(left()));
  case NOT:
    return Value::boolean(!ops::asBool(left()));
  case MULT: return binaryOpEager(left, right, ops::multiply);
  case DIV: return binaryOpEager(left, right, ops::divide);
  case MOD: return binaryOpEager(left, right, ops::modulo);
  case PLUS: return binaryOpEager(left, right, ops::add);
  case MINUS: return binaryOpEager(left, right, ops::subtract);
  case CONCAT: return binaryOpEager(left, right, ops::concat);
  case EQ: return binaryOpEager(left, right, ops::equal);
  case NE: return binaryOpEager(left, right, ops::notEqual);
  case LT: return binaryOpEager(left, right, ops::less);
  case LE: return binaryOpEager(left, right, ops::lessEqual);
  case GT: return binaryOpEager(left, right, ops::greater);
  case GE: return binaryOpEager(left, right, ops::greaterEqual);
  case AND: return binaryOpLazy(left, right, ops::LogicalAnd{});
  case OR: return binaryOpLazy(left, right, ops::LogicalOr{});
  }
  throw logic_error("OpExpr with an unknown operator");
}

void CompoundStmt::eval(EvalContext &ctx) const {
  for (const auto &stmt : stmts_)
    stmt->eval(ctx);
}

void AssignStmt::eval(EvalContext &ctx) const {
  Value value = value_->eval(ctx);
  const Bindings *bindings = target_->bindings();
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
  if (index >= globals.size()) {
    // Slots may have gaps when an earlier top-level branch was skipped.
    // Record before resizing so allocation failure is also safe to undo.
    ctx.undoLog().record([&globals, size = globals.size()]() noexcept {
      while (globals.size() > size)
        globals.pop_back();
    });
    globals.resize(index + 1);
  } else {
    // Capture the vector and index, not an element reference: later global
    // declarations can reallocate the vector before rollback.
    ctx.undoLog().record(
        [&globals, index, old = globals[index]]() mutable noexcept {
          globals[index] = std::move(old);
        });
  }
  globals[index] = std::move(value);
}
