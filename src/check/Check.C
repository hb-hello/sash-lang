#include "Ast.h"
#include "Attributes.h"
#include "Builtins.h"
#include "CheckContext.h"

#include <cassert>
#include <stdexcept>

/*
 * The semantic check phase: name resolution, scope rules, type checking, and
 * the flow checks (break placement, missing returns).
 */

namespace {

// Reports a check error at loc. Checking stops at the first one: the throw
// unwinds every Guard, checkProgram rolls the journal back, and
// the driver prints what(). Same "line:column: message" form as yyerror.
[[noreturn]] void error(const SrcLoc &loc, const string &message) {
  throw runtime_error(to_string(loc.line) + ":" + to_string(loc.column) + ": " +
                      message);
}

// Checks expr where its result is used as a value, so its type must never
// be void. what names it in the message ("list element").
const Type *checkNotVoid(CheckContext &ctx, ExprNode *expr,
                         const string &what) {
  const Type *type = expr->check(ctx);
  if (!ctx.types().forbidKind(type, Type::VOID))
    error(expr->loc(), what + " has no value");
  return type;
}

// Unifies actual with the type its position requires, or reports
// "<item> has type <actual>, expected <expected>" at loc. item names the
// position: "list element", "dictionary key", "argument 2 of 'f'". Both
// types are printed with one printer, so a shared variable has one name in
// both; they may include bindings unify made before it failed.
void requireType(CheckContext &ctx, const Type *actual, const Type *expected,
                 const SrcLoc &loc, const string &item) {
  if (ctx.types().unify(actual, expected))
    return;
  auto [actualText, expectedText] = typeStrings(actual, expected);
  error(loc, item + " has type " + actualText + ", expected " + expectedText);
}

// A condition must be bool. Command conditions already produce bool through
// CmdCondExpr; an unresolved type variable is constrained by unification.
void checkCondition(CheckContext &ctx, ExprNode *condition) {
  const Type *type = condition->check(ctx);
  requireType(ctx, type, ctx.types().boolType(), condition->loc(), "condition");
}

// Check in a fresh lexical scope and synthesize the body's flow result.
// Accept StmtNode because an else branch can itself be an IfStmt (elif).
// The guard restores the enclosing scope even when checking throws.
Flow checkBlock(CheckContext &ctx, StmtNode *body, ScopeKind kind) {
  ScopeStack::Guard scope(ctx.scopes(), kind);
  return body->check(ctx);
}

// Declares name in the current scope as a kind with type scheme, declared
// by node, and returns its new Bindings; nullptr if the current scope
// already declares name (enclosing scopes do not count: an inner
// declaration hides an outer one). replace permits replacing a local
// declaration after the caller has checked that redefinition is legal.
// journaled: a failed input removes the declaration.
Bindings *declare(CheckContext &ctx, const string &name, NameKind kind,
                  const Scheme &scheme, ProgramElem *node,
                  bool replace = false) {
  const Symbol *symbol = ctx.symbols().insert(name);
  bool exists = ctx.scopes().lookupLocal(symbol) != nullptr;
  if (exists && !replace)
    return nullptr;
  Bindings *bindings = ctx.bindings().make();
  bindings->insert(kind);
  bindings->insert(scheme);
  if (kind == NameKind::VARIABLE)
    bindings->insert(Offset{ctx.allocateOffset()});
  bindings->insert(node ? node->loc() : SrcLoc("<builtin>"));
  if (node)
    bindings->insert<ProgramElem *>(node);
  if (exists)
    ctx.scopes().replace(symbol, bindings);
  else
    ctx.scopes().insert(symbol, bindings);
  return bindings;
}

// Built-ins live in GLOBAL as ordinary functions protected by ReadOnly.
void declareBuiltins(CheckContext &ctx) {
  assert(ctx.scopes().depth() == 1 && ctx.scopes().kind() == ScopeKind::GLOBAL);
  for (const Builtin &builtin : builtinSchemes(ctx.types())) {
    Bindings *bindings = declare(ctx, builtin.name, NameKind::FUNCTION,
                                builtin.scheme, nullptr);
    if (!bindings)
      error(SrcLoc("<builtin>"), "'" + builtin.name + "' is already declared");
    bindings->insert(ReadOnly{});
    bindings->insert(FrameSize{builtin.scheme.type()->arity()});
    bindings->insert(builtin.definition);
  }
}

// Read-only declarations cannot be assigned, redefined, or shadowed.
// This is independent of declaration kind, including built-in functions.
void checkNotReadOnly(const CheckContext &ctx, const string &name,
                      const SrcLoc &loc) {
  const Symbol *symbol = ctx.symbols().find(name);
  if (!symbol)
    return;
  if (Bindings *bindings = ctx.scopes().lookup(symbol))
    if (bindings->get<ReadOnly>())
      error(loc, "'" + name + "' is read-only");
}

// Definition names may replace a function with a function or a command
// with a command. ReadOnly also prevents shadowing an enclosing name.
void checkNameConflict(const CheckContext &ctx, const string &name,
                       NameKind kind, const SrcLoc &loc) {
  checkNotReadOnly(ctx, name, loc);
  const Symbol *symbol = ctx.symbols().find(name);
  if (!symbol)
    return;
  if (Bindings *local = ctx.scopes().lookupLocal(symbol)) {
    NameKind previous = *local->get<NameKind>();
    if (previous != kind || kind == NameKind::VARIABLE) {
      const char *label = previous == NameKind::VARIABLE   ? "variable"
                          : previous == NameKind::FUNCTION ? "function"
                                                           : "command";
      error(loc, "'" + name + "' is already defined as a " + label +
                     " in this scope");
    }
  }
}

// Functions and commands may be defined globally or directly in a body.
void checkDefAllowed(const ScopeStack &scopes, NameKind kind,
                     const SrcLoc &loc) {
  assert(kind == NameKind::FUNCTION || kind == NameKind::COMMAND);
  ScopeKind scope = scopes.kind();
  if (scope != ScopeKind::GLOBAL && scope != ScopeKind::DEFINITION) {
    const char *label = kind == NameKind::FUNCTION ? "function" : "command";
    error(loc, string(label) + " definitions are only allowed at top level or "
                               "directly inside a definition");
  }
}

// Search the current scope and its ancestors within this definition.
// Test for a match before stopping at DEFINITION, so it can itself be
// found for return checks, but an enclosing definition's loop cannot.
bool inScopeKind(const ScopeStack &scopes, ScopeKind kind) {
  for (size_t i = scopes.depth(); i-- > 0;) {
    ScopeKind current = scopes.kind(i);
    if (current == kind)
      return true;
    if (current == ScopeKind::DEFINITION)
      return false;
  }
  return false;
}

// Blocks and loops inherit their definition's owner. No owner at top level.
const Type *returnType(const ScopeStack &scopes) {
  if (!inScopeKind(scopes, ScopeKind::DEFINITION))
    return nullptr;
  Bindings *owner = scopes.owner();
  assert(owner);
  const Type *type = resolve(owner->get<Scheme>()->type());
  assert(type->isFun());
  return type->result();
}

// The declaration name refers to from the current scope, or nullptr.
// Scopes are searched from inner to outer. Once the search has left a
// DEFINITION scope (a fun or cmd body), variables of the scopes around it
// are hidden, except GLOBAL's; functions and commands stay visible. A
// hidden variable is skipped and reported through hidden, so the caller
// can say why the name is not visible.
Bindings *lookup(const CheckContext &ctx, const string &name,
                 bool *hidden = nullptr) {
  if (hidden)
    *hidden = false;
  const Symbol *symbol = ctx.symbols().find(name);
  if (!symbol)
    return nullptr; // never declared anywhere
  const ScopeStack &scopes = ctx.scopes();
  bool leftDefinition = false;
  for (size_t i = scopes.depth(); i-- > 0;) {
    if (Bindings *bindings = scopes.lookupIn(i, symbol)) {
      bool isVariable = *bindings->get<NameKind>() == NameKind::VARIABLE;
      if (!leftDefinition || !isVariable || scopes.kind(i) == ScopeKind::GLOBAL)
        return bindings;
      if (hidden)
        *hidden = true;
    }
    if (scopes.kind(i) == ScopeKind::DEFINITION)
      leftDefinition = true;
  }
  return nullptr;
}

// Shell arguments use bare names as variable values or literal text, and
// bare integers as text. Parentheses always request expression checking.
// Redirection targets disable the bare-integer exception.
void checkCmdArg(CheckContext &ctx, ExprNode *arg,
                 const string &what = "command argument",
                 bool allowIntegerText = true) {
  if (!arg->parenthesized()) {
    if (auto *name = dynamic_cast<VarExpr *>(arg)) {
      Bindings *bindings = lookup(ctx, name->name());
      if (!bindings || *bindings->get<NameKind>() != NameKind::VARIABLE) {
        name->bind(ctx, nullptr); // literal text, not a declaration use
        return;
      }
      name->bind(ctx, bindings);
      requireType(ctx, bindings->get<Scheme>()->type(), ctx.types().stringType(),
                  arg->loc(), what + " '" + name->name() + "'");
      return;
    }
    if (auto *literal = dynamic_cast<ValueExpr *>(arg))
      if (allowIntegerText && literal->value().type() == Literal::INT_VALUE)
        return;
  }
  const Type *type = checkNotVoid(ctx, arg, what);
  requireType(ctx, type, ctx.types().stringType(), arg->loc(), what);
}

// Checks a call of the function declared by bindings, named name, with
// args, and returns the type of its result. Each call instantiates the
// function's scheme, so calls of a polymorphic function are independent.
const Type *checkFunctionCall(CheckContext &ctx, const string &name,
                              Bindings *bindings,
                              const vector<unique_ptr<ExprNode>> &args,
                              const SrcLoc &loc) {
  const Type *fun = resolve(ctx.types().instantiate(*bindings->get<Scheme>()));
  assert(fun->isFun() && "a function's scheme is a function type");

  if (fun->arity() != args.size())
    error(loc, "'" + name + "' expects " + to_string(fun->arity()) +
                   (fun->arity() == 1 ? " argument" : " arguments") +
                   ", found " + to_string(args.size()));

  vector<ExprNode *> checkedArgs;
  checkedArgs.reserve(args.size());
  for (size_t i = 0; i < args.size(); ++i) {
    string item = "argument " + to_string(i + 1) + " of '" + name + "'";
    const Type *type = checkNotVoid(ctx, args[i].get(), item);
    requireType(ctx, type, fun->param(i), args[i]->loc(), item);
    checkedArgs.push_back(args[i].get());
  }
  CheckResult result = checkBuiltin(name, ctx.types(), checkedArgs, fun);
  if (!result.success)
    error(loc, "'" + name + "': " +
                   result.message.value_or("built-in argument check failed"));
  return fun;
}

} // namespace

// Initialize built-ins once, independently of each input's transaction.
// A failed input rolls back its changes without removing the built-ins.
void checkProgram(CompoundStmt *program) {
  static CheckContext &ctx = []() -> CheckContext & {
    CheckContext &context = checkContext();
    try {
      declareBuiltins(context);
    } catch (...) {
      context.undoLog().rollback();
      throw;
    }
    context.undoLog().commit();
    return context;
  }();
  try {
    if (!program)
      throw invalid_argument("Cannot check a null program");
    program->check(ctx);
  } catch (...) {
    ctx.undoLog().rollback();
    throw;
  }
  // Evaluation commits the same journal. Check-only callers settle it.
}

// ---------------------------------------------------------------------------
// Expressions

const Type *ValueExpr::check(CheckContext &ctx) {
  // A literal: its type follows from the value's tag alone.
  switch (value_.type()) {
  case Literal::INT_VALUE:
    return ctx.types().intType();
  case Literal::STRING_VALUE:
    return ctx.types().stringType();
  case Literal::BOOL_VALUE:
    return ctx.types().boolType();
  }
  throw logic_error("ValueExpr with an unknown value tag");
}

void Bound::bind(CheckContext &ctx, Bindings *bindings) {
  ctx.undoLog().assign(bindings_, bindings);
}

Bindings *VarExpr::resolve(CheckContext &ctx) {
  bool hidden;
  Bindings *bindings = lookup(ctx, name_, &hidden);
  if (!bindings) {
    if (hidden)
      error(loc(), "variable '" + name_ +
                       "' belongs to an enclosing definition and is not "
                       "visible here");
    error(loc(), "undefined name '" + name_ + "'");
  }
  bind(ctx, bindings);
  return bindings;
}

const Type *VarExpr::check(CheckContext &ctx) {
  // A name used as a value. Parents that use a name some other way (an
  // assignment target, a command head) handle it themselves instead.
  Bindings *bindings = resolve(ctx);
  switch (*bindings->get<NameKind>()) {
  case NameKind::VARIABLE:
    // A variable's type is shared by every use, never instantiated.
    return bindings->get<Scheme>()->type();
  case NameKind::FUNCTION: {
    // A bare function name is a call with no arguments.
    const Type *call = checkFunctionCall(ctx, name_, bindings, {}, loc());
    ctx.undoLog().assign(callType_, call);
    return call->result();
  }
  case NameKind::COMMAND:
    error(loc(), "'" + name_ +
                     "' is a command; commands cannot be used in expressions");
  }
  throw logic_error("VarExpr bound to an unknown kind of name");
}

const Type *OpExpr::check(CheckContext &ctx) {
  // The operator decides the type every operand must have and the type of
  // the result; then each operand is checked against it in order.
  TypeStore &types = ctx.types();
  const Type *operand = nullptr;
  const Type *result = nullptr;
  switch (op_) {
  case NEG:
  case MULT:
  case DIV:
  case MOD:
  case PLUS:
  case MINUS:
    operand = result = types.intType();
    break;
  case NOT:
  case AND:
  case OR:
    operand = result = types.boolType();
    break;
  case CONCAT:
    // Both operands one container type: strings with strings, lists with
    // lists of the same element. The result is that type.
    operand = result = types.cont(types.freshVar(), types.freshVar(),
                                  types.freshVar(), types.freshVar());
    break;
  case EQ:
  case NE:
  case LT:
  case LE:
  case GT:
  case GE:
    // Any type, as long as it is the same on both sides.
    operand = types.freshVar();
    result = types.boolType();
    break;
  }
  if (!operand)
    throw logic_error("OpExpr with an unknown operator");

  for (size_t i = 0; i < args_.size(); ++i) {
    const char *side = args_.size() == 1 ? "" : i == 0 ? "left " : "right ";
    string item = side + string("operand of ") + opText(op_);
    const Type *type = checkNotVoid(ctx, args_[i].get(), item);
    requireType(ctx, type, operand, args_[i]->loc(), item);
  }
  return result;
}

const Type *InvocationExpr::check(CheckContext &ctx) {
  // Only a named function can be applied.
  auto *callee = dynamic_cast<VarExpr *>(callee_.get());
  if (!callee)
    error(callee_->loc(), "only a named function can be applied");
  const string &name = callee->name();
  Bindings *bindings = callee->resolve(ctx);
  switch (*bindings->get<NameKind>()) {
  case NameKind::FUNCTION: {
    const Type *call = checkFunctionCall(ctx, name, bindings, args_, loc());
    ctx.undoLog().assign(callType_, call);
    return call->result();
  }
  case NameKind::VARIABLE:
    error(callee->loc(), "'" + name + "' is a variable, not a function");
  case NameKind::COMMAND:
    error(callee->loc(),
          "'" + name +
              "' is a command; commands cannot be used in expressions");
  }
  throw logic_error("InvocationExpr callee bound to an unknown kind of name");
}

const Type *ListExpr::check(CheckContext &ctx) {
  // Every element has one type. An empty list leaves it open: [] is
  // List('a) until something decides 'a.
  TypeStore &types = ctx.types();
  const Type *elemType = types.freshVar();
  for (auto &elem : elems_) {
    const Type *type = checkNotVoid(ctx, elem.get(), "list element");
    requireType(ctx, type, elemType, elem->loc(), "list element");
  }
  return types.listOf(elemType);
}

const Type *TupleExpr::check(CheckContext &ctx) {
  // A pair; its two components are unrelated.
  assert(elems_.size() == 2 && "expected 2 elements in tuple");
  const Type *first = checkNotVoid(ctx, elems_[0].get(), "pair component");
  const Type *second = checkNotVoid(ctx, elems_[1].get(), "pair component");
  return ctx.types().tupleOf(first, second);
}

const Type *DictExpr::check(CheckContext &ctx) {
  // Every key has one type, and every value another. {:} leaves both open.
  // Duplicate keys are not a type error; keys need not be literals.
  TypeStore &types = ctx.types();
  const Type *keyType = types.freshVar();
  const Type *valueType = types.freshVar();
  for (auto &[key, value] : entries_) {
    const Type *type = checkNotVoid(ctx, key.get(), "dictionary key");
    requireType(ctx, type, keyType, key->loc(), "dictionary key");
    type = checkNotVoid(ctx, value.get(), "dictionary value");
    requireType(ctx, type, valueType, value->loc(), "dictionary value");
  }
  return types.dictOf(keyType, valueType);
}

const Type *ShellWordExpr::check(CheckContext &ctx) {
  // A shell word is literal text: String.
  return ctx.types().stringType();
}

const Type *CaptureExpr::check(CheckContext &ctx) {
  // $(cmd): the captured output is a String. The grammar puts & only at the
  // top of a command, and only a command statement may run in background.
  if (auto *op = dynamic_cast<OpCmd *>(cmd_.get());
      op && op->op() == OpCmd::BACKGROUND)
    error(op->loc(), "background command in a command substitution");
  cmd_->check(ctx);
  return ctx.types().stringType();
}

const Type *CmdCondExpr::check(CheckContext &ctx) {
  // A command used as a condition: its success is the truth value, which a
  // background command does not have.
  if (auto *op = dynamic_cast<OpCmd *>(cmd_.get());
      op && op->op() == OpCmd::BACKGROUND)
    error(op->loc(), "background command in a condition");
  cmd_->check(ctx);
  return ctx.types().boolType();
}

// ---------------------------------------------------------------------------
// Statements

Flow CompoundStmt::check(CheckContext &ctx) {
  // Check each statement in order.
  Flow flow = Flow::FallsThrough;
  for (auto &stmt : stmts_) {
    // Still check unreachable statements, but they cannot change the flow
    // established by the reachable prefix.
    Flow next = stmt->check(ctx);
    if (flow == Flow::FallsThrough)
      flow = next;
  }
  return flow;
}

Flow AssignStmt::check(CheckContext &ctx) {
  // The value first, so `x = x + 1` needs an x that already exists.
  const Type *type = checkNotVoid(ctx, value_.get(), "the right-hand side");

  const string &name = target_->name();
  checkNotReadOnly(ctx, name, target_->loc());
  Bindings *bindings = lookup(ctx, name);
  if (!bindings) {
    // Nothing visible, including a hidden variable of an enclosing
    // definition: this assignment declares a new variable here, with the
    // value's type.
    bindings = declare(ctx, name, NameKind::VARIABLE, Scheme::monomorphic(type),
                       target_.get());
    assert(bindings && "lookup missed a name in the current scope");
  } else {
    switch (*bindings->get<NameKind>()) {
    case NameKind::FUNCTION:
      error(target_->loc(), "cannot assign to function '" + name + "'");
    case NameKind::COMMAND:
      error(target_->loc(), "cannot assign to command '" + name + "'");
    case NameKind::VARIABLE:
      // An existing variable keeps its type: the value must match it.
      requireType(ctx, type, bindings->get<Scheme>()->type(), value_->loc(),
                  "the value assigned to '" + name + "'");
      break;
    }
  }
  target_->bind(ctx, bindings);
  return Flow::FallsThrough;
}

Flow ExprStmt::check(CheckContext &ctx) {
  // Keep the type so evaluation can suppress void results.
  const Type *type = expr_->check(ctx);
  ctx.undoLog().assign(resultType_, type);
  return Flow::FallsThrough;
}

Flow ReturnStmt::check(CheckContext &ctx) {
  const Type *expected = returnType(ctx.scopes());
  if (!expected)
    error(loc(), "return outside a function or command");
  const Type *actual = expr_
                           ? checkNotVoid(ctx, expr_.get(), "the return value")
                           : ctx.types().voidType();
  // A bare return has type void, including in commands whose result is int.
  requireType(ctx, actual, expected, loc(), "the return value");
  return Flow::Returns;
}

Flow CmdStmt::check(CheckContext &ctx) {
  cmd_->check(ctx);
  return Flow::FallsThrough;
}

Flow IfStmt::check(CheckContext &ctx) {
  checkCondition(ctx, cond_.get());
  // Check both branches in independent scopes, even if one always returns.
  // An elif is another IfStmt and composes through the same flow result.
  Flow thenFlow = checkBlock(ctx, then_.get(), ScopeKind::BLOCK);
  Flow elseFlow = else_ ? checkBlock(ctx, else_.get(), ScopeKind::BLOCK)
                        : Flow::FallsThrough;
  return thenFlow == Flow::Returns && elseFlow == Flow::Returns
             ? Flow::Returns
             : Flow::FallsThrough;
}

Flow WhileStmt::check(CheckContext &ctx) {
  checkCondition(ctx, cond_.get());
  checkBlock(ctx, body_.get(), ScopeKind::LOOP);
  // Conservatively allow zero iterations, regardless of the body's flow.
  return Flow::FallsThrough;
}

Flow BreakStmt::check(CheckContext &ctx) {
  if (!inScopeKind(ctx.scopes(), ScopeKind::LOOP))
    error(loc(), "break outside a loop");
  return Flow::FallsThrough;
}

Flow ContinueStmt::check(CheckContext &ctx) {
  if (!inScopeKind(ctx.scopes(), ScopeKind::LOOP))
    error(loc(), "continue outside a loop");
  return Flow::FallsThrough;
}

Flow FunDefStmt::check(CheckContext &ctx) {
  // 1. Validate placement and the name before publishing a declaration.
  ScopeStack &scopes = ctx.scopes();
  TypeStore &types = ctx.types();
  checkDefAllowed(scopes, NameKind::FUNCTION, loc());
  checkNameConflict(ctx, name(), NameKind::FUNCTION, loc());

  Bindings *function;
  const Type *type;
  {
    // 2. Create the provisional type at the definition's inference level.
    TypeStore::LevelGuard level(types);
    vector<const Type *> parameters;
    for (unsigned i = 0; i < arity(); ++i)
      parameters.push_back(types.freshVar());
    type = types.funOf(parameters, types.freshVar());

    // 3. Publish before checking the body, so recursion shares this type.
    // Redefinitions get fresh bindings; earlier uses retain the old ones.
    function = declare(ctx, name(), NameKind::FUNCTION,
                       Scheme::monomorphic(type), this, true);
    bind(ctx, function);

    // 4. Open the body scope and declare its parameters.
    ScopeStack::Guard scope(scopes, ScopeKind::DEFINITION, function);
    CheckContext::FrameGuard frame(ctx);
    for (unsigned i = 0; i < arity(); ++i) {
      Param *parameter = param(i);
      checkNotReadOnly(ctx, parameter->name(), parameter->loc());
      Bindings *bindings =
          declare(ctx, parameter->name(), NameKind::VARIABLE,
                  Scheme::monomorphic(parameters[i]), parameter);
      if (!bindings)
        error(parameter->loc(),
              "duplicate parameter '" + parameter->name() + "'");
      parameter->bind(ctx, bindings);
    }

    // 5. Check the body and require a return on every path.
    if (body()->check(ctx) == Flow::FallsThrough)
      error(loc(), "not every path through function '" + name() +
                       "' ends with a return");
    function->insert(FrameSize{frame.size()});
  }

  // 6. Generalize at the enclosing level, after both guards have exited.
  ctx.undoLog().assign(*function->get<Scheme>(), types.generalize(type));
  return Flow::FallsThrough;
}

Flow CmdDefStmt::check(CheckContext &ctx) {
  // 1. Validate placement and the name, just as for a function.
  ScopeStack &scopes = ctx.scopes();
  TypeStore &types = ctx.types();
  checkDefAllowed(scopes, NameKind::COMMAND, loc());
  checkNameConflict(ctx, name(), NameKind::COMMAND, loc());

  // 2. Declare the fixed String * ... -> int type. No generalization.
  TypeStore::LevelGuard level(types);
  const Type *stringType = types.stringType();
  const Type *type =
      types.funOf(vector<const Type *>(arity(), stringType), types.intType());
  Bindings *command = declare(ctx, name(), NameKind::COMMAND,
                              Scheme::monomorphic(type), this, true);
  bind(ctx, command);

  // 3. Open the body scope and bind the named String parameters.
  ScopeStack::Guard scope(scopes, ScopeKind::DEFINITION, command);
  CheckContext::FrameGuard frame(ctx);
  for (unsigned i = 0; i < arity(); ++i) {
    Param *parameter = param(i);
    // A named argv deliberately overrides the implicit command argument
    // list, including one inherited from an enclosing command.
    if (parameter->name() != "argv")
      checkNotReadOnly(ctx, parameter->name(), parameter->loc());
    Bindings *bindings = declare(ctx, parameter->name(), NameKind::VARIABLE,
                                 Scheme::monomorphic(stringType), parameter);
    if (!bindings)
      error(parameter->loc(),
            "duplicate parameter '" + parameter->name() + "'");
    parameter->bind(ctx, bindings);
  }

  // 4. Supply the argument list only if argv is not a named parameter.
  // A named argv stays an ordinary String parameter with its own value.
  if (!scopes.lookupLocal(ctx.symbols().insert("argv"))) {
    Bindings *arguments =
        declare(ctx, "argv", NameKind::VARIABLE,
                Scheme::monomorphic(types.listOf(stringType)), argv());
    assert(arguments);
    argv()->bind(ctx, arguments);
  }

  // 5. Check the body. Reaching its end is allowed for commands.
  body()->check(ctx);
  command->insert(FrameSize{frame.size()});
  return Flow::FallsThrough;
}

// ---------------------------------------------------------------------------
// Commands

void PrimitiveCmd::check(CheckContext &ctx) {
  if (auto *name = dynamic_cast<VarExpr *>(head_.get())) {
    Bindings *bindings = lookup(ctx, name->name());
    if (bindings && *bindings->get<NameKind>() == NameKind::COMMAND) {
      name->bind(ctx, bindings);
      const Type *type = resolve(bindings->get<Scheme>()->type());
      assert(type->isFun());
      if (args_.size() < type->arity())
        error(name->loc(), "command '" + name->name() + "' expects at least " +
                               to_string(type->arity()) +
                               (type->arity() == 1 ? " argument" : " arguments") +
                               ", found " + to_string(args_.size()));
    } else {
      // An external command name, even if a variable or function shares it.
      name->bind(ctx, nullptr);
    }
  } else {
    checkCmdArg(ctx, head_.get(), "command head");
  }
  for (auto &arg : args_)
    checkCmdArg(ctx, arg.get());
}

void OpCmd::check(CheckContext &ctx) {
  // Check every operand, including ones evaluation may short-circuit.
  for (auto &arg : args_)
    arg->check(ctx);
}

void FileRedirCmd::check(CheckContext &ctx) {
  cmd_->check(ctx);
  checkCmdArg(ctx, file_.get(), "redirection target", false);
}
