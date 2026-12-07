#include "Ast.h"
#include "Attributes.h"
#include "Bindings.h"
#include "EvalContext.h"
#include "EvalHelpers.h"
#include "UndoLog.h"
#include "Value.h"
#include "ValueOps.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <unordered_set>

EvalContext &evalContext() {
  static EvalContext context;
  return context;
}

// Initialized before installing the handler; no lazy initialization or
// allocation is performed from signal context.
static EvalContext *signalContext = nullptr;
static void handleSigint(int) { signalContext->requestInterrupt(); }

// Runs before main: SIGINT starts with its default action even if the
// parent left it ignored, so Ctrl+C at the first prompt terminates.
static const struct DefaultSigint {
  DefaultSigint() {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, nullptr) < 0) {
      std::perror("sigaction");
      std::_Exit(2);
    }
  }
} defaultSigint;

// While evaluating, SIGINT only requests an interrupt; outside evaluation
// (e.g. at the interactive prompt) it keeps its default terminating action.
class EvaluationSignals {
public:
  EvaluationSignals() {
    signalContext = &evalContext();
    signalContext->clearInterrupt();
    struct sigaction action{};
    action.sa_handler = handleSigint;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, nullptr) < 0)
      throw std::system_error(errno, std::generic_category(), "sigaction");
  }
  ~EvaluationSignals() {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
  }
  EvaluationSignals(const EvaluationSignals &) = delete;
  EvaluationSignals &operator=(const EvaluationSignals &) = delete;
};

/*
 * Interpreter entry-point. The driver calls this after checkProgram
 * for each script or complete interactive input. Returns the status of the
 * last command it ran, 0 if it ran none, or 130 if interrupted.
 */
int evaluateProgram(CompoundStmt *program) {
  UndoLog &log = undoLog();
  // Emplaced inside the try so a failed install still rolls back the
  // checker's undo entries, and held until return so the catch handlers
  // also run with SIGINT handled.
  std::optional<EvaluationSignals> signals;
  try {
    signals.emplace();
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
    ctx.setLastStatus(0); // only the commands this input runs count
    program->eval(ctx);
    ctx.checkInterrupt();
  } catch (const EvalContext::Interrupted &interruption) {
    log.rollback();
    std::cerr << interruption.message << '\n';
    evalContext().clearInterrupt();
    evalContext().setLastStatus(130);
    return 130;
  } catch (...) {
    log.rollback();
    throw;
  }
  log.commit();
  // The last command's status, as for a user-defined command's body.
  return evalContext().lastStatus();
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

Value CaptureExpr::eval(EvalContext &ctx) const {
  ctx.checkInterrupt();
  if (isBuiltinCd(cmd_.get())) {
    ctx.setLastStatus(rejectForkedCd());
    return Value::string("");
  }
  auto captured = ctx.cmdRunner().capture([&]() { return cmd_->eval(ctx); });
  if (captured.status == 128 + SIGINT && ctx.interrupted())
    throw EvalContext::Interrupted{
        "command substitution cancelled; current input discarded"};
  ctx.checkInterrupt();
  ctx.setLastStatus(captured.status);
  // Only trailing newlines are removed, preserving internal newlines and
  // other whitespace. Move the completed buffer into the string Value.
  while (!captured.output.empty() && captured.output.back() == '\n')
    captured.output.pop_back();
  return Value::string(std::move(captured.output));
}

// Statements

void CompoundStmt::eval(EvalContext &ctx) const {
  for (const auto &stmt : stmts_) {
    ctx.checkInterrupt();
    stmt->eval(ctx);
    ctx.checkInterrupt();
  }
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
  while (value_ops::asBool(cond_->eval(ctx))) {
    ctx.checkInterrupt();
    body_->eval(ctx);
  }
}

void CmdStmt::eval(EvalContext &ctx) const {
  ctx.setLastStatus(cmd_->eval(ctx));
}

// Commands

int PrimitiveCmd::eval(EvalContext &ctx) const {
  ctx.checkInterrupt();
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
  if (isBuiltinCd(this))
    return runCd(words);
  const std::string commandName = defined ? name->name()
                                         : value_ops::asString(words[0]);
  const int status = defined ? runCmdDef(ctx, defined, std::move(words))
                            : ctx.cmdRunner().runCmd(words);
  if (status == 128 + SIGINT) {
    const std::string message = "command " + commandName + " cancelled";
    if (ctx.interrupted())
      throw EvalContext::Interrupted{message + "; current input discarded"};
    std::cerr << message << '\n';
  }
  ctx.checkInterrupt();
  return status;
}

int OpCmd::eval(EvalContext &ctx) const {
  ctx.checkInterrupt();
  switch (op_) {
  case BACKGROUND: {
    // The checker allows & only on a command statement. The child evaluates
    // the whole operand, which may be a list or a user-defined command.
    const CmdNode *cmd = args_[0].get();
    if (isBuiltinCd(cmd))
      return rejectForkedCd();
    ctx.cmdRunner().runInBackground([&ctx, cmd]() { return cmd->eval(ctx); });
    return 0;
  }
  case PIPE: {
    std::vector<std::function<int()>> stages;
    std::vector<const CmdNode *> cdStages;
    auto collect = [&](auto &&self, const CmdNode *node) -> void {
      const auto *op = dynamic_cast<const OpCmd *>(node);
      if (op && op->op() == PIPE) {
        self(self, op->arg(0));
        self(self, op->arg(1));
      } else {
        cdStages.push_back(node);
        stages.emplace_back([&ctx, node]() { return node->eval(ctx); });
      }
    };
    collect(collect, this);
    if (std::any_of(cdStages.begin(), cdStages.end(), isBuiltinCd))
      return rejectForkedCd();
    const int status = ctx.cmdRunner().runPipeline(stages);
    if (status == 128 + SIGINT) {
      if (ctx.interrupted())
        throw EvalContext::Interrupted{"pipeline cancelled; current input discarded"};
      std::cerr << "pipeline cancelled\n";
    }
    ctx.checkInterrupt();
    return status;
  }
  case AND: {
    const int status = args_[0]->eval(ctx);
    ctx.checkInterrupt();
    return status == 0 ? args_[1]->eval(ctx) : status;
  }
  case OR: {
    const int status = args_[0]->eval(ctx);
    ctx.checkInterrupt();
    return status != 0 ? args_[1]->eval(ctx) : status;
  }
  }
  throw std::logic_error("evaluation is not implemented");
}

int FileRedirCmd::eval(EvalContext &ctx) const {
  ctx.checkInterrupt();
  // The parser wraps successive redirects around the preceding command.
  // Unwrap first, then prepare/apply them left to right so the last wins.
  std::vector<const FileRedirCmd *> nodes;
  const CmdNode *command = this;
  while (auto *redirect = dynamic_cast<const FileRedirCmd *>(command)) {
    nodes.push_back(redirect);
    command = redirect->cmd();
  }
  std::vector<CmdRunner::Redirection> redirects;
  for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
    ctx.checkInterrupt();
    const ExprNode *file = (*it)->file();
    const auto *name = dynamic_cast<const VarExpr *>(file);
    const std::string path = name && !name->parenthesized() && !name->bindings()
        ? name->name() : value_ops::asString(file->eval(ctx));
    CmdRunner::Redirection::Mode mode;
    switch ((*it)->type()) {
    case INPUT: mode = CmdRunner::Redirection::INPUT; break;
    case OUTPUT: mode = CmdRunner::Redirection::OUTPUT; break;
    case APPEND: mode = CmdRunner::Redirection::APPEND; break;
    default: throw std::logic_error("Unknown redirection mode");
    }
    redirects.push_back({mode, path});
  }
  // cd must change this process's directory: the child only opens the
  // files, reporting a failure as for any command, and cd runs here after.
  if (isBuiltinCd(command)) {
    const int opened =
        ctx.cmdRunner().runRedirected(redirects, []() { return 0; });
    return opened == 0 ? command->eval(ctx) : opened;
  }
  const int status = ctx.cmdRunner().runRedirected(
      redirects, [&]() { return command->eval(ctx); });
  if (status == 128 + SIGINT) {
    if (ctx.interrupted())
      throw EvalContext::Interrupted{
          "redirected command cancelled; current input discarded"};
    std::cerr << "redirected command cancelled\n";
  }
  ctx.checkInterrupt();
  return status;
}
