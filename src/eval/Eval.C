#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"
#include "EvalContext.h"
#include "EvalHelpers.h"
#include "UndoLog.h"
#include "Value.h"
#include "ValueOps.h"

#include <cassert>
#include <iostream>
#include <stdexcept>
#include <unordered_set>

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
    EvalContext &ctx = evalContext();
    // Collect background commands that finished since the last input, even
    // if this one runs no command.
    ctx.cmdRunner().reapBackground();
    auto &globals = ctx.globals();
    // One snapshot covers every global write, including vector growth.
    // Values share read-only storage; container updates replace their values.
    // Registered after checking, this restores globals before checker undo.
    log.record([&globals, snapshot = globals]() mutable noexcept {
      globals.swap(snapshot);
    });
    program->eval(ctx);
  } catch (...) {
    log.rollback();
    throw;
  }
  log.commit();
  // TODO: Return the last exit status once EvalContext tracks execution state.
  return 0;
}

// Expressions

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

Value ShellWordExpr::eval(EvalContext &) const { return Value::string(text_); }

Value CmdCondExpr::eval(EvalContext &ctx) const {
  const int status = cmd_->eval(ctx);
  ctx.setLastStatus(status);
  return Value::boolean(status == 0);
}

Value VarExpr::eval(EvalContext &ctx) const {
  const Bindings *bound = bindings();
  assert(bound && bound->get<NameKind>());
  switch (*bound->get<NameKind>()) {
  case NameKind::VARIABLE: {
    const auto *location = bound->get<Offset>();
    assert(location);
    const auto offset = location->offset;
    if (offset >= 0)
      return ctx.globals().at(static_cast<std::size_t>(offset));
    assert(!ctx.callStack().empty() && ctx.callStack().back());
    return ctx.callStack()
        .back()
        ->vals[static_cast<std::size_t>(-(offset + 1))];
  }
  case NameKind::FUNCTION:
    // A bare function name calls its bound definition with no arguments.
    return runDef(ctx, bound, {});
  case NameKind::COMMAND:
    throw std::logic_error("Commands cannot be evaluated as values");
  }
  throw std::logic_error("VarExpr bound to an unknown name kind");
}

Value InvocationExpr::eval(EvalContext &ctx) const {
  const auto *callee = dynamic_cast<const VarExpr *>(callee_.get());
  assert(callee && callee->bindings());
  const Bindings *bound = callee->bindings();
  assert(bound->get<NameKind>() &&
         *bound->get<NameKind>() == NameKind::FUNCTION);

  std::optional<ValueType> resultTag;
  if (resultType_) {
    const Type *type = resolve(resultType_);
    if (type->isStr())
      resultTag = STRING_VALUE;
    else if (type->isList())
      resultTag = LIST_VALUE;
    else if (type->isDict())
      resultTag = DICT_VALUE;
  }
  return runDef(ctx, bound, args_, resultTag);
}

Value ListExpr::eval(EvalContext &ctx) const {
  std::vector<Value> values;
  values.reserve(elems_.size());
  for (const auto &elem : elems_)
    values.push_back(elem->eval(ctx));
  return Value::list(std::move(values));
}

Value TupleExpr::eval(EvalContext &ctx) const {
  assert(elems_.size() == 2 && "expected 2 elements in tuple");
  Value first = elems_[0]->eval(ctx);
  Value second = elems_[1]->eval(ctx);
  return Value::pair(std::move(first), std::move(second));
}

Value DictExpr::eval(EvalContext &ctx) const {
  std::vector<std::pair<Value, Value>> entries;
  entries.reserve(entries_.size());
  std::unordered_set<Value, ValueHash> keys;
  for (const auto &[keyExpr, valueExpr] : entries_) {
    Value key = keyExpr->eval(ctx);
    Value value = valueExpr->eval(ctx);
    // Literal duplicate keys are errors; the factory also serves dictionary
    // merging, where replacing an existing key is intentional.
    if (!keys.insert(key).second)
      throw std::runtime_error("Duplicate dictionary key");
    entries.emplace_back(std::move(key), std::move(value));
  }
  return Value::dict(std::move(entries));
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
  case MULT:
    return binaryOpEager(left, right, ops::multiply);
  case DIV:
    return binaryOpEager(left, right, ops::divide);
  case MOD:
    return binaryOpEager(left, right, ops::modulo);
  case PLUS:
    return binaryOpEager(left, right, ops::add);
  case MINUS:
    return binaryOpEager(left, right, ops::subtract);
  case CONCAT:
    return binaryOpEager(left, right, ops::concat);
  case EQ:
    return binaryOpEager(left, right, ops::equal);
  case NE:
    return binaryOpEager(left, right, ops::notEqual);
  case LT:
    return binaryOpEager(left, right, ops::less);
  case LE:
    return binaryOpEager(left, right, ops::lessEqual);
  case GT:
    return binaryOpEager(left, right, ops::greater);
  case GE:
    return binaryOpEager(left, right, ops::greaterEqual);
  case AND:
    return binaryOpLazy(left, right, ops::LogicalAnd{});
  case OR:
    return binaryOpLazy(left, right, ops::LogicalOr{});
  }
  throw logic_error("OpExpr with an unknown operator");
}

// TODO: Capture expression

// Statements

void CompoundStmt::eval(EvalContext &ctx) const {
  for (const auto &stmt : stmts_)
    stmt->eval(ctx);
}

void ExprStmt::eval(EvalContext &ctx) const {
  Value result = expr_->eval(ctx);
  if (resultType_ && resolve(resultType_)->kind == Type::VOID)
    return;
  result.print(std::cout);
  std::cout << '\n';
}

void ReturnStmt::eval(EvalContext &ctx) const {
  assert(!ctx.callStack().empty());
  throw ReturnValue{expr_ ? expr_->eval(ctx) : Value{}};
}

void AssignStmt::eval(EvalContext &ctx) const {
  Value value = value_->eval(ctx);
  writeSlot(ctx, target_->bindings(), std::move(value));
}

void IfStmt::eval(EvalContext &ctx) const {
  if (value_ops::asBool(cond_->eval(ctx)))
    then_->eval(ctx);
  else if (else_)
    else_->eval(ctx);
}

void WhileStmt::eval(EvalContext &ctx) const {
  while (value_ops::asBool(cond_->eval(ctx)))
    body_->eval(ctx);
}

void CmdStmt::eval(EvalContext &ctx) const {
  ctx.setLastStatus(cmd_->eval(ctx));
}

// Commands

int PrimitiveCmd::eval(EvalContext &ctx) const {
  // The checker binds a head name only to a user-defined command.
  const auto *name = dynamic_cast<const VarExpr *>(head_.get());
  const Bindings *defined = name ? name->bindings() : nullptr;

  // Every word becomes a string Value, evaluated left to right in this
  // process. A name the checker left unbound and an unparenthesized integer
  // literal are literal text; the rest are string expressions.
  auto word = [&ctx](const ExprNode *expr) {
    if (!expr->parenthesized()) {
      if (auto *name = dynamic_cast<const VarExpr *>(expr);
          name && !name->bindings())
        return Value::string(name->name());
      if (auto *literal = dynamic_cast<const ValueExpr *>(expr);
          literal && literal->value().type() == Literal::INT_VALUE)
        return Value::string(std::to_string(literal->value().integer()));
    }
    return expr->eval(ctx);
  };

  // A user-defined command gets only its arguments; an external one gets
  // its name first, as argv[0].
  std::vector<Value> words;
  words.reserve(1 + args_.size());
  if (!defined)
    words.push_back(word(head_.get()));
  for (const auto &arg : args_)
    words.push_back(word(arg.get()));
  return defined ? runCmdDef(ctx, defined, std::move(words))
                 : ctx.cmdRunner().runCmd(words);
}

int OpCmd::eval(EvalContext &ctx) const {
  switch (op_) {
  case BACKGROUND: {
    // The checker allows & only on a command statement. The child evaluates
    // the whole operand, which may be a list or a user-defined command.
    const CmdNode *cmd = args_[0].get();
    ctx.cmdRunner().runInBackground([&ctx, cmd]() { return cmd->eval(ctx); });
    return 0;
  }
  case PIPE:
  case AND:
  case OR:
    break;
  }
  throw std::logic_error("evaluation is not implemented");
}
