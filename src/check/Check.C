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

[[noreturn]] void notYet(const char *what) {
  throw logic_error(string(what) + " is not implemented yet");
}

// Reports a check error at loc. Checking stops at the first one: the throw
// unwinds every Guard, checkProgram's transaction rolls the input back, and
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

// Declares name in the current scope as a kind with type scheme, declared
// by node, and returns its new Bindings; nullptr if the current scope
// already declares name (enclosing scopes do not count: an inner
// declaration hides an outer one).
// journaled: a failed input removes the declaration.
Bindings *declare(CheckContext &ctx, const string &name, NameKind kind,
                  const Scheme &scheme, ProgramElem *node) {
  assert(node);
  const Symbol *symbol = ctx.symbols().insert(name);
  if (ctx.scopes().lookupLocal(symbol))
    return nullptr;
  Bindings *bindings = ctx.bindings().make();
  bindings->insert(kind);
  bindings->insert(scheme);
  bindings->insert(node->loc());
  bindings->insert<ProgramElem *>(node);
  ctx.scopes().insert(symbol, bindings);
  return bindings;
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

// Checks a call of the function declared by bindings, named name, with
// args, and returns the type of its result. Each call instantiates the
// function's scheme, so calls of a polymorphic function are independent.
// TODO: built-ins (BuiltinChecks::callType for the type, checkArgs after
// the arguments) once they are declared.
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

  for (size_t i = 0; i < args.size(); ++i) {
    string item = "argument " + to_string(i + 1) + " of '" + name + "'";
    const Type *type = checkNotVoid(ctx, args[i].get(), item);
    requireType(ctx, type, fun->param(i), args[i]->loc(), item);
  }
  return fun->result();
}

} // namespace

// ---------------------------------------------------------------------------
// Expressions

const Type *ValueExpr::check(CheckContext &ctx) {
  // A literal: its type follows from the value's tag alone.
  switch (value_.type()) {
  case Value::INT_VALUE:
    return ctx.types().intType();
  case Value::STRING_VALUE:
    return ctx.types().stringType();
  case Value::BOOL_VALUE:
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
  case NameKind::FUNCTION:
    // A bare function name is a call with no arguments.
    return checkFunctionCall(ctx, name_, bindings, {}, loc());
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
  case NameKind::FUNCTION:
    return checkFunctionCall(ctx, name, bindings, args_, loc());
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
  // $(cmd): the captured output is a String.
  cmd_->check(ctx);
  return ctx.types().stringType();
}

const Type *CmdCondExpr::check(CheckContext &ctx) {
  // A command used as a condition: its success is the truth value.
  cmd_->check(ctx);
  return ctx.types().boolType();
}

// ---------------------------------------------------------------------------
// Statements

void CompoundStmt::check(CheckContext &ctx) {
  // Check each statement in order. Opens no scope: the enclosing node
  // (checkProgram, a definition, an if or while) decides that.
  for (auto &stmt : stmts_)
    stmt->check(ctx);
}

void AssignStmt::check(CheckContext &ctx) {
  // The value first, so `x = x + 1` needs an x that already exists.
  const Type *type = checkNotVoid(ctx, value_.get(), "the right-hand side");

  const string &name = target_->name();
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
      if (bindings->get<ReadOnly>())
        error(target_->loc(), "variable '" + name + "' is read-only");
      // An existing variable keeps its type: the value must match it.
      requireType(ctx, type, bindings->get<Scheme>()->type(), value_->loc(),
                  "the value assigned to '" + name + "'");
      break;
    }
  }
  target_->bind(ctx, bindings);
}

void ExprStmt::check([[maybe_unused]] CheckContext &ctx) {
  // (expr) as a statement: check the expression; its value, if any, is
  // dropped, so a void result (push ...) is fine here.
  expr_->check(ctx);
  notYet("ExprStmt::check");
}

void ReturnStmt::check([[maybe_unused]] CheckContext &ctx) {
  // returnType(ctx): the result of the current definition's function type
  // (the owner of the current scope), or nullptr at top level, where
  // return is an error "return outside a function or command".
  // - With a value: expect it to match the return type ("the return
  //   value", or "a command's return value (its exit code)" in a cmd,
  //   where the return type is int).
  // - Bare, in a fun: the function returns nothing, so unify the return
  //   type with void; failure is "return without a value in a function
  //   that returns <type>".
  // - Bare, in a cmd: allowed; it returns the last exit code.
  // Then setAlwaysReturns(true).
  notYet("ReturnStmt::check");
}

void CmdStmt::check([[maybe_unused]] CheckContext &ctx) {
  // A command as a statement: check the command.
  notYet("CmdStmt::check");
}

void IfStmt::check([[maybe_unused]] CheckContext &ctx) {
  // checkCondition. Then checkBlock(then, BLOCK) and, if there is an else
  // part, checkBlock(else, BLOCK): separate scopes, so a variable first
  // assigned in one branch is not visible in the other or after the if.
  // An elif is an IfStmt as the else part and nests the same way.
  // Always returns only if both branches do (no else: never).
  notYet("IfStmt::check");
}

void WhileStmt::check([[maybe_unused]] CheckContext &ctx) {
  // checkCondition, then checkBlock(body, LOOP): the LOOP scope is what
  // makes break and continue legal inside. The body may run zero times,
  // so a while never counts as always returning.
  notYet("WhileStmt::check");
}

void BreakStmt::check([[maybe_unused]] CheckContext &ctx) {
  // inLoop(ctx): walking outward from the current scope, a LOOP scope
  // comes before any DEFINITION scope (a loop around a fun's definition
  // does not count inside its body). Otherwise "break outside a loop".
  notYet("BreakStmt::check");
}

void ContinueStmt::check([[maybe_unused]] CheckContext &ctx) {
  // As BreakStmt: "continue outside a loop" unless inLoop(ctx).
  notYet("ContinueStmt::check");
}

void FunDefStmt::check([[maybe_unused]] CheckContext &ctx) {
  // 1. Placement: only in GLOBAL or directly in a DEFINITION scope
  //    (ctx.scopes().kind()), not inside an if or while block.
  // 2. In a block of its own, with a LevelGuard:
  //    a. fresh variables for each parameter and for the result, and
  //       their function type, all at the raised level;
  //    b. declare the name in the enclosing scope with that type,
  //       monomorphic, with this as its ProgramElem* attribute, so the body can
  //       call itself and recursive calls share one type. rejectReserved first.
  //       If the current scope already has the name (scopes().lookupLocal): a
  //       function gets a new Bindings collection with the new scheme and
  //       location (earlier uses keep the old collection); any other kind is
  //       "already defined as a <kind> in this scope";
  //    c. a DEFINITION scope Guard with the function bindings as owner;
  //       declare each parameter with variable attributes and its Param
  //       node as ProgramElem*; attach the bindings to that Param
  //       (rejectReserved; declare returning nullptr means "duplicate
  //       parameter");
  //    d. check the body with alwaysReturns reset; if it does not always
  //       return, "not every path through function '<name>' ends with a
  //       return".
  // 3. After the block (the level back to the enclosing one): the
  //    scheme attribute is updated through the journal to generalize(type).
  // setAlwaysReturns(false): defining a function returns nothing.
  notYet("FunDefStmt::check");
}

void CmdDefStmt::check([[maybe_unused]] CheckContext &ctx) {
  // Like FunDefStmt, with these differences:
  //   - every parameter is a String and the result int (an exit code), so
  //     the type is String * ... -> int and never generalized; attach
  //     command attributes and this as ProgramElem* to the declaration.
  //   - a parameter named argv is an error ("'argv' is reserved in
  //     commands");
  //   - after the parameters, declare argv with read-only variable
  //     attributes and type List(String), holding every argument;
  //   - return is optional, so there is no missing-return check.
  notYet("CmdDefStmt::check");
}

// ---------------------------------------------------------------------------
// Commands

void PrimitiveCmd::check([[maybe_unused]] CheckContext &ctx) {
  // The head:
  //   - a VarExpr whose resolved bindings have command attributes: a call
  //     of that command; it needs at least one argument per named parameter
  //     ("command 'c' expects at least 2 arguments, found 1"), and any
  //     extra ones reach argv;
  //   - any other VarExpr: an external command, even if it names a
  //     function or variable; nothing to check;
  //   - anything else (a word, a capture): checkCmdArg.
  // Then checkCmdArg for every argument:
  //   - bare (not parenthesized) VarExpr: the value of a visible variable,
  //     which must be a String ("command argument '<name>'"); not a
  //     variable, it is literal text and fine;
  //   - bare integer literal: literal text, fine (`head -n 5`);
  //   - anything else, and any parenthesized argument: an expression,
  //     checkNotVoid, expected to be a String.
  notYet("PrimitiveCmd::check");
}

void OpCmd::check([[maybe_unused]] CheckContext &ctx) {
  // Pipe, &&, || and &: check each operand command.
  notYet("OpCmd::check");
}

void FileRedirCmd::check([[maybe_unused]] CheckContext &ctx) {
  // Check the command, then the file with checkCmdArg as a redirection
  // target: the same rules as a command argument, except that a bare
  // integer literal is not a file name and must be a String like any
  // other expression ("redirection target").
  notYet("FileRedirCmd::check");
}
