#include "Ast.h"
#include "Attributes.h"
#include "CheckContext.h"

#include <cassert>
#include <initializer_list>
#include <string>

static ReturnStmt *returning(ExprNode *expr = nullptr) {
  return new ReturnStmt(expr, {});
}

static CompoundStmt *block(StmtNode *statement = nullptr) {
  auto *result = new CompoundStmt(nullptr, {});
  if (statement)
    result->add(statement);
  return result;
}

static unique_ptr<FunDefStmt> makeFunction(const string &name,
                                      initializer_list<string> names,
                                      StmtNode *statement) {
  auto *params = new vector<Param *>;
  for (const auto &name : names)
    params->push_back(new Param(name, {}));
  auto *body = new CompoundStmt(nullptr, {});
  if (statement)
    body->add(statement);
  return make_unique<FunDefStmt>(name, params, body, SrcLoc{});
}

static unique_ptr<CmdDefStmt> makeCommand(const string &name,
                                        initializer_list<string> names,
                                        StmtNode *statement = nullptr) {
  auto *params = new vector<Param *>;
  for (const auto &name : names)
    params->push_back(new Param(name, {}));
  auto *body = new CompoundStmt(nullptr, {});
  if (statement)
    body->add(statement);
  return make_unique<CmdDefStmt>(name, params, body, SrcLoc{});
}

static void check(CheckContext &ctx, DefStmt &fn) {
  ctx.undoLog().commit(); // Keep setup independent of this definition.
  try {
    assert(fn.check(ctx) == Flow::FallsThrough);
  } catch (...) {
    ctx.undoLog().rollback();
    throw;
  }
  ctx.undoLog().commit();
  assert(ctx.types().level() == 0);
}

static void fails(CheckContext &ctx, DefStmt &fn, const string &message) {
  size_t depth = ctx.scopes().depth();
  try {
    check(ctx, fn);
    assert(false && "expected a check error");
  } catch (const runtime_error &error) {
    assert(string(error.what()).find(message) != string::npos);
  }
  assert(ctx.scopes().depth() == depth && ctx.types().level() == 0);
  assert(fn.bindings() == nullptr);
  for (unsigned i = 0; i < fn.arity(); ++i)
    assert(fn.param(i)->bindings() == nullptr);
}

int main() {
  CheckContext ctx;
  auto *use = new VarExpr("x", {});
  auto id = makeFunction("id", {"x"}, returning(use));
  check(ctx, *id);
  auto *original = id->bindings();
  assert(*original->get<ProgramElem *>() == id.get());
  assert(use->bindings() == id->param(0)->bindings());
  assert(*use->bindings()->get<ProgramElem *>() == id->param(0));
  auto scheme = original->get<Scheme>();
  const Type *first = ctx.types().instantiate(*scheme);
  const Type *second = ctx.types().instantiate(*scheme);
  assert(first->param(0) == first->result());
  assert(first->param(0) != second->param(0));
  assert(ctx.types().unify(first->param(0), ctx.types().intType()));
  assert(ctx.types().unify(second->param(0), ctx.types().boolType()));

  // Recursion sees the provisional monomorphic type and current definition.
  auto *self = new VarExpr("recur", {});
  auto *arg = new VarExpr("n", {});
  auto recur = makeFunction("recur", {"n"}, returning(
      new InvocationExpr(self, new vector<ExprNode *>{arg}, {})));
  check(ctx, *recur);
  assert(self->bindings() == recur->bindings());
  assert(arg->bindings() == recur->param(0)->bindings());
  assert(resolve(recur->bindings()->get<Scheme>()->type()->param(0)) ==
         resolve(arg->bindings()->get<Scheme>()->type()));

  // Failure restores the old mapping and clears AST bindings.
  auto missing = makeFunction("id", {"z"}, nullptr);
  fails(ctx, *missing, "not every path");
  const Symbol *idName = ctx.symbols().find("id");
  assert(ctx.scopes().lookup(idName) == original);
  auto duplicate = makeFunction("dup", {"x", "x"}, nullptr);
  fails(ctx, *duplicate, "duplicate parameter");
  assert(ctx.scopes().lookup(ctx.symbols().find("dup")) == nullptr);

  auto replacement = makeFunction("id", {}, returning(nullptr));
  check(ctx, *replacement);
  assert(ctx.scopes().lookup(idName) == replacement->bindings());
  assert(replacement->bindings() != original);
  assert(*original->get<ProgramElem *>() == id.get());

  auto nested = makeFunction("inner", {}, returning(nullptr));
  auto outer = makeFunction("outer", {}, nested.release());
  fails(ctx, *outer, "not every path"); // nested return is not outer return

  auto misplaced = makeFunction("bad", {}, nullptr);
  {
    ScopeStack::Guard block(ctx.scopes(), ScopeKind::BLOCK);
    fails(ctx, *misplaced, "only allowed");
  }

  // Collisions with non-functions and reserved names are rejected.
  auto *reserved = ctx.bindings().make();
  reserved->insert(NameKind::VARIABLE);
  auto *name = ctx.symbols().insert("taken");
  ctx.scopes().insert(name, reserved);
  auto collision = makeFunction("taken", {}, nullptr);
  fails(ctx, *collision, "already defined as a variable");
  auto *builtin = ctx.bindings().make();
  builtin->insert(NameKind::FUNCTION);
  builtin->insert(ReadOnly{});
  const Symbol *builtinName = ctx.symbols().insert("builtin");
  ctx.scopes().insert(builtinName, builtin);
  auto fn = makeFunction("builtin", {}, nullptr);
  fails(ctx, *fn, "read-only");
  auto param = makeFunction("reservedParam", {"builtin"}, nullptr);
  fails(ctx, *param, "read-only");
  {
    ScopeStack::Guard nestedScope(ctx.scopes(), ScopeKind::DEFINITION);
    fails(ctx, *fn, "read-only"); // no shadowing in nested definitions
  }
  AssignStmt assignment(new VarExpr("builtin", {}),
                        new ValueExpr(Literal(1L), {}), {});
  try {
    ctx.undoLog().commit();
    assignment.check(ctx);
    assert(false);
  } catch (const runtime_error &error) {
    ctx.undoLog().rollback();
    assert(string(error.what()).find("read-only") != string::npos);
  }
  assert(ctx.scopes().lookup(builtinName) == builtin);

  auto *argvUse = new VarExpr("argv", {});
  auto command = makeCommand("greet", {"who"}, new ExprStmt(argvUse, {}));
  check(ctx, *command); // fallthrough is allowed
  Bindings *oldCommand = command->bindings();
  const Type *commandType = oldCommand->get<Scheme>()->type();
  assert(*oldCommand->get<NameKind>() == NameKind::COMMAND);
  assert(*oldCommand->get<ProgramElem *>() == command.get());
  assert(commandType->arity() == 1 && commandType->param(0)->isStr());
  assert(commandType->result() == ctx.types().intType());
  assert(ctx.types().instantiate(*oldCommand->get<Scheme>()) == commandType);
  assert(argvUse->bindings() == command->argv()->bindings());
  assert(!argvUse->bindings()->get<ReadOnly>());
  assert(*argvUse->bindings()->get<ProgramElem *>() == command->argv());
  const Type *argvType = argvUse->bindings()->get<Scheme>()->type();
  assert(argvType->isList() && argvType->args[1]->isStr());
  assert(ctx.scopes().lookup(ctx.symbols().find("argv")) == nullptr);

  auto *namedUse = new VarExpr("argv", {});
  auto namedArgv = makeCommand("namedArgv", {"argv"}, new ExprStmt(namedUse, {}));
  check(ctx, *namedArgv);
  assert(namedArgv->argv() == namedArgv->param(0));
  assert(namedUse->bindings() == namedArgv->param(0)->bindings());
  assert(!namedUse->bindings()->get<ReadOnly>());
  assert(namedUse->bindings()->get<Scheme>()->type()->isStr());
  assert(*namedUse->bindings()->get<ProgramElem *>() == namedArgv->param(0));
  auto duplicateCmd = makeCommand("duplicateCmd", {"argv", "argv"});
  fails(ctx, *duplicateCmd, "duplicate parameter");
  auto wrongType = makeCommand("wrongType", {"x"},
      new AssignStmt(new VarExpr("x", {}), new ValueExpr(Literal(1L), {}), {}));
  fails(ctx, *wrongType, "expected String");
  assert(wrongType->argv()->bindings() == nullptr);

  auto writableArgv = makeCommand("writableArgv", {},
      new AssignStmt(new VarExpr("argv", {}), new ListExpr(nullptr, {}), {}));
  check(ctx, *writableArgv);

  auto badReplacement = makeCommand("greet", {},
      new AssignStmt(new VarExpr("argv", {}), new ValueExpr(Literal(1L), {}), {}));
  fails(ctx, *badReplacement, "expected List(String)");
  assert(badReplacement->argv()->bindings() == nullptr);
  assert(ctx.scopes().lookup(ctx.symbols().find("greet")) == oldCommand);
  auto newCommand = makeCommand("greet", {});
  check(ctx, *newCommand);
  assert(newCommand->bindings() != oldCommand);
  assert(ctx.scopes().lookup(ctx.symbols().find("greet")) == newCommand->bindings());
  auto commandOverFunction = makeCommand("id", {});
  fails(ctx, *commandOverFunction, "already defined as a function");
  auto functionOverCommand = makeFunction("greet", {}, nullptr);
  fails(ctx, *functionOverCommand, "already defined as a command");
  newCommand->bindings()->insert(ReadOnly{});
  auto immutableCommand = makeCommand("greet", {});
  fails(ctx, *immutableCommand, "read-only");
  auto badPlacement = makeCommand("badPlacement", {});
  {
    ScopeStack::Guard block(ctx.scopes(), ScopeKind::BLOCK);
    fails(ctx, *badPlacement, "command definitions are only allowed");
  }
  auto innerCommand = makeCommand("innerCmd", {"argv"});
  auto outerCommand = makeCommand("outerCmd", {}, innerCommand.release());
  check(ctx, *outerCommand); // named argv can shadow an outer implicit argv

  // Branch flow composes with elif, and conditions constrain inference.
  auto *condition = new VarExpr("condition", {});
  auto branches = makeFunction("branches", {"condition"},
      new IfStmt(condition, block(returning(nullptr)),
                 new IfStmt(new ValueExpr(Literal(true), {}),
                            block(returning(nullptr)),
                            block(returning(nullptr)), {}), {}));
  check(ctx, *branches);
  assert(resolve(branches->param(0)->bindings()->get<Scheme>()->type()) ==
         ctx.types().boolType());
  auto partial = makeFunction("partial", {},
      new IfStmt(new ValueExpr(Literal(true), {}),
                 block(returning(nullptr)), nullptr, {}));
  fails(ctx, *partial, "not every path");
  auto badCondition = makeFunction("badCondition", {},
      new IfStmt(new ValueExpr(Literal(1L), {}), block(), nullptr, {}));
  fails(ctx, *badCondition, "expected bool");
  auto loopReturn = makeFunction("loopReturn", {},
      new WhileStmt(new ValueExpr(Literal(true), {}),
                    block(returning(nullptr)), {}));
  fails(ctx, *loopReturn, "not every path");

  // Branch-local declarations do not leak into siblings or after the if.
  auto *thenTarget = new VarExpr("branchLocal", {});
  auto *elseTarget = new VarExpr("branchLocal", {});
  auto separate = makeCommand("separate", {},
      new IfStmt(new ValueExpr(Literal(true), {}),
          block(new AssignStmt(thenTarget, new ValueExpr(Literal(1L), {}), {})),
          block(new AssignStmt(elseTarget, new ValueExpr(Literal(false), {}), {})), {}));
  check(ctx, *separate);
  assert(thenTarget->bindings() != elseTarget->bindings());
  assert(ctx.scopes().lookup(ctx.symbols().find("branchLocal")) == nullptr);
  auto invalidElse = makeCommand("invalidElse", {},
      new IfStmt(new ValueExpr(Literal(true), {}),
                 block(returning(new ValueExpr(Literal(1L), {}))),
                 block(new ExprStmt(new VarExpr("undefinedElse", {}), {})), {}));
  fails(ctx, *invalidElse, "undefined name"); // else checked even after Returns
  auto forbiddenLoopDef = makeCommand("forbiddenLoopDef", {},
      new WhileStmt(new ValueExpr(Literal(true), {}),
                    block(makeCommand("notAllowed", {}).release()), {}));
  fails(ctx, *forbiddenLoopDef, "command definitions are only allowed");

  auto intCommand = makeCommand("intCommand", {}, returning(new ValueExpr(Literal(0L), {})));
  check(ctx, *intCommand);
  auto bareCommand = makeCommand("bareCommand", {}, returning());
  fails(ctx, *bareCommand, "void, expected int");
  auto stringCommand = makeCommand("stringCommand", {},
                                   returning(new ValueExpr(Literal(string("bad")), {})));
  fails(ctx, *stringCommand, "expected int");
  auto mixedReturns = makeFunction("mixedReturns", {},
      new IfStmt(new ValueExpr(Literal(true), {}), block(returning()),
                 block(returning(new ValueExpr(Literal(1L), {}))), {}));
  fails(ctx, *mixedReturns, "expected void");
  auto loopControl = makeCommand("loopControl", {},
      new WhileStmt(new ValueExpr(Literal(true), {}),
          block(new IfStmt(new ValueExpr(Literal(true), {}),
                    block(new BreakStmt({})), block(new ContinueStmt({})), {})), {}));
  check(ctx, *loopControl);
  auto noLoopBreak = makeCommand("noLoopBreak", {}, new BreakStmt({}));
  fails(ctx, *noLoopBreak, "break outside a loop");
  auto noLoopContinue = makeFunction("noLoopContinue", {}, new ContinueStmt({}));
  fails(ctx, *noLoopContinue, "continue outside a loop");

  // Even if an outer scope is a loop, a definition boundary hides it.
  {
    ScopeStack::Guard loop(ctx.scopes(), ScopeKind::LOOP);
    ScopeStack::Guard definition(ctx.scopes(), ScopeKind::DEFINITION,
                                 command->bindings());
    fails(ctx, *noLoopBreak, "break outside a loop");
    fails(ctx, *noLoopContinue, "continue outside a loop");
  }
  ReturnStmt topReturn(nullptr, {});
  try {
    ctx.undoLog().commit();
    topReturn.check(ctx);
    assert(false);
  } catch (const runtime_error &error) {
    ctx.undoLog().rollback();
    assert(string(error.what()).find("return outside") != string::npos);
  }

  // Primitive command calls: minimum arity, argument conversion, and binding.
  // Deliberately exclude command-head clashes with variables/functions.
  auto targetCommand = makeCommand("primitiveTarget", {"first", "second"});
  check(ctx, *targetCommand);
  auto *callHead = new VarExpr("primitiveTarget", {});
  auto *stringArg = new VarExpr("text", {});
  auto *literalArg = new VarExpr("literalWord", {});
  auto caller = makeCommand("primitiveCaller", {"text"},
      new CmdStmt(new PrimitiveCmd(callHead,
          new vector<ExprNode *>{stringArg, new ValueExpr(Literal(7L), {}), literalArg},
          {}), {}));
  check(ctx, *caller); // bare integer and extra literal argument are accepted
  assert(callHead->bindings() == targetCommand->bindings());
  assert(stringArg->bindings() == caller->param(0)->bindings());
  assert(literalArg->bindings() == nullptr);

  auto *shortHead = new VarExpr("primitiveTarget", {});
  auto tooFew = makeCommand("primitiveTooFew", {},
      new CmdStmt(new PrimitiveCmd(shortHead,
          new vector<ExprNode *>{new ShellWordExpr("one", {})}, {}), {}));
  fails(ctx, *tooFew, "expects at least 2 arguments, found 1");
  assert(shortHead->bindings() == nullptr); // failed call binding rolls back

  auto *parenthesizedInt = new ValueExpr(Literal(7L), {});
  parenthesizedInt->setParenthesized();
  auto badExtra = makeCommand("primitiveBadExtra", {},
      new CmdStmt(new PrimitiveCmd(new VarExpr("primitiveTarget", {}),
          new vector<ExprNode *>{new ShellWordExpr("one", {}),
                                new ShellWordExpr("two", {}), parenthesizedInt},
          {}), {}));
  fails(ctx, *badExtra, "expected String"); // extra arguments are checked too

  auto *parenthesizedName = new VarExpr("missingCmdArg", {});
  parenthesizedName->setParenthesized();
  auto missingArg = makeCommand("primitiveMissingArg", {},
      new CmdStmt(new PrimitiveCmd(new ShellWordExpr("/bin/echo", {}),
          new vector<ExprNode *>{parenthesizedName}, {}), {}));
  fails(ctx, *missingArg, "undefined name 'missingCmdArg'");

  auto intArg = makeCommand("primitiveIntVariable", {});
  intArg->body()->add(new AssignStmt(new VarExpr("number", {}),
                                    new ValueExpr(Literal(7L), {}), {}));
  intArg->body()->add(new CmdStmt(new PrimitiveCmd(
      new ShellWordExpr("/bin/echo", {}),
      new vector<ExprNode *>{new VarExpr("number", {})}, {}), {}));
  fails(ctx, *intArg, "expected String"); // only integer literals become text

  auto *parenthesizedString = new VarExpr("text", {});
  parenthesizedString->setParenthesized();
  auto stringExpr = makeCommand("primitiveStringExpression", {"text"},
      new CmdStmt(new PrimitiveCmd(new ShellWordExpr("/bin/echo", {}),
          new vector<ExprNode *>{parenthesizedString}, {}), {}));
  check(ctx, *stringExpr);
  assert(parenthesizedString->bindings() == stringExpr->param(0)->bindings());

  // The public entry point initializes real built-ins once, even when the
  // first user input fails. Later inputs reuse their bindings and schemes.
  auto rejectedBuiltin = makeFunction("len", {}, returning());
  auto rejectedProgram = unique_ptr<CompoundStmt>(block(rejectedBuiltin.release()));
  try {
    checkProgram(rejectedProgram.get());
    checkContext().undoLog().commit();
    assert(false);
  } catch (const runtime_error &error) {
    assert(string(error.what()).find("read-only") != string::npos);
  }
  auto *lenText = new VarExpr("len", {});
  auto *lenList = new VarExpr("len", {});
  auto builtinProgram = unique_ptr<CompoundStmt>(block(new ExprStmt(
      new InvocationExpr(lenText,
          new vector<ExprNode *>{new ValueExpr(Literal(string("hello")), {})}, {}), {})));
  builtinProgram->add(new ExprStmt(new InvocationExpr(lenList,
      new vector<ExprNode *>{new ListExpr(nullptr, {})}, {}), {}));
  checkProgram(builtinProgram.get());
  checkContext().undoLog().commit();
  assert(lenText->bindings() == lenList->bindings());
  assert(lenText->bindings()->get<ReadOnly>());
  assert(lenText->bindings()->get<ProgramElem *>() == nullptr);
  auto *laterLen = new VarExpr("len", {});
  auto laterProgram = unique_ptr<CompoundStmt>(block(new ExprStmt(
      new InvocationExpr(laterLen,
          new vector<ExprNode *>{new ListExpr(nullptr, {})}, {}), {})));
  checkProgram(laterProgram.get());
  checkContext().undoLog().commit();
  assert(laterLen->bindings() == lenText->bindings());

  auto call = [](const string &name, vector<ExprNode *> args) {
    return new InvocationExpr(new VarExpr(name, {}),
                              new vector<ExprNode *>(move(args)), {});
  };
  auto pair = []() {
    return new TupleExpr(new vector<ExprNode *>{new ValueExpr(Literal(1L), {}),
        new ValueExpr(Literal(string("text")), {})}, {});
  };
  auto *selected = new VarExpr("selectedComponent", {});
  auto getProgram = unique_ptr<CompoundStmt>(block(new AssignStmt(selected,
      call("get", {pair(), new ValueExpr(Literal(1L), {})}), {})));
  checkProgram(getProgram.get());
  checkContext().undoLog().commit();
  assert(resolve(selected->bindings()->get<Scheme>()->type())->isStr());

  auto failsProgram = [](CompoundStmt *program, const string &message) {
    unique_ptr<CompoundStmt> owned(program);
    try {
      checkProgram(program);
      checkContext().undoLog().commit();
      assert(false);
    } catch (const runtime_error &error) {
      assert(string(error.what()).find(message) != string::npos);
    }
  };
  failsProgram(block(new ExprStmt(call("get", {pair(), new ValueExpr(Literal(2L), {})}), {})),
               "literal 0 or 1");
  auto dynamicIndex = unique_ptr<CompoundStmt>(block(new AssignStmt(
      new VarExpr("getIndex", {}), new ValueExpr(Literal(0L), {}), {})));
  checkProgram(dynamicIndex.get());
  checkContext().undoLog().commit();
  failsProgram(block(new ExprStmt(call("get", {pair(), new VarExpr("getIndex", {})}), {})),
               "literal 0 or 1");
  failsProgram(block(new ExprStmt(call("get", {pair()}), {})), "expects 2 arguments");
  failsProgram(block(new ExprStmt(call("push", {new ListExpr(nullptr, {}),
      new ValueExpr(Literal(1L), {})}), {})), "writable variable");

  auto mutableList = unique_ptr<CompoundStmt>(block(new AssignStmt(
      new VarExpr("mutableList", {}), new ListExpr(nullptr, {}), {})));
  mutableList->add(new ExprStmt(call("push", {new VarExpr("mutableList", {}),
      new ValueExpr(Literal(1L), {})}), {}));
  checkProgram(mutableList.get());
  checkContext().undoLog().commit();
  auto argvMutation = makeCommand("argvMutation", {}, new ExprStmt(call("push", {
      new VarExpr("argv", {}), new ValueExpr(Literal(string("extra")), {})}), {}));
  auto argvProgram = unique_ptr<CompoundStmt>(block(argvMutation.release()));
  checkProgram(argvProgram.get());
  checkContext().undoLog().commit();

  // Successful checking leaves one shared journal pending for evaluation.
  // Simulate a later runtime failure and verify both states roll back.
  auto pending = unique_ptr<CompoundStmt>(block(new AssignStmt(
      new VarExpr("pendingRuntime", {}), new ValueExpr(Literal(1L), {}), {})));
  checkProgram(pending.get());
  assert(&checkContext().undoLog() == &::undoLog());
  const auto *pendingName = checkContext().symbols().find("pendingRuntime");
  assert(checkContext().scopes().lookup(pendingName));
  int runtimeValue = 0;
  ::undoLog().assign(runtimeValue, 1);
  ::undoLog().rollback();
  assert(runtimeValue == 0 && ::undoLog().empty());
  assert(!checkContext().scopes().lookup(pendingName));

  ctx.undoLog().commit();
}
