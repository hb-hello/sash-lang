#include "Ast.h"
#include "Attributes.h"
#include "CheckContext.h"
#include "EvalContext.h"

#include <cassert>
#include <initializer_list>
#include <string>
#include <type_traits>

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

static void checkStorageLayout() {
  CheckContext ctx;
  auto assign = [](const string &name) {
    return new AssignStmt(new VarExpr(name, {}),
                          new ValueExpr(Literal(1L), {}), SrcLoc{});
  };
  auto global = unique_ptr<CompoundStmt>(block(assign("global")));
  global->check(ctx);
  ctx.undoLog().commit();
  auto *globalBinding = ctx.scopes().lookup(ctx.symbols().find("global"));
  assert(globalBinding->get<Offset>()->offset == 0);

  auto *local = new VarExpr("local", {});
  auto *branch = new VarExpr("branch", {});
  auto *loop = new VarExpr("loop", {});
  auto *localUse = new VarExpr("local", {});
  auto inner = makeFunction("inner", {"a", "b"}, returning(new VarExpr("a", {})));
  auto *innerNode = inner.get();
  auto *body = block(new AssignStmt(local, new ValueExpr(Literal(1L), {}), {}));
  body->add(inner.release());
  body->add(new IfStmt(new ValueExpr(Literal(true), {}),
      block(new AssignStmt(branch, new ValueExpr(Literal(1L), {}), {})), nullptr, {}));
  body->add(new WhileStmt(new ValueExpr(Literal(false), {}),
      block(new AssignStmt(loop, new ValueExpr(Literal(1L), {}), {})), {}));
  body->add(assign("local")); // Reassignment does not allocate another slot.
  body->add(assign("global")); // Neither does writing a visible global.
  body->add(returning(localUse));
  auto outer = makeFunction("outer", {"p"}, body);
  check(ctx, *outer);
  assert(outer->bindings()->get<FrameSize>()->size == 4);
  assert(outer->param(0)->bindings()->get<Offset>()->offset == -1);
  assert(local->bindings()->get<Offset>()->offset == -2);
  assert(branch->bindings()->get<Offset>()->offset == -3);
  assert(loop->bindings()->get<Offset>()->offset == -4);
  assert(localUse->bindings() == local->bindings());
  assert(innerNode->bindings()->get<FrameSize>()->size == 2);
  assert(innerNode->param(0)->bindings()->get<Offset>()->offset == -1);
  assert(ctx.globalSlotCount() == 1);

  auto command = makeCommand("command", {"p"});
  check(ctx, *command);
  assert(command->bindings()->get<FrameSize>()->size == 2);
  assert(command->argv()->bindings()->get<Offset>()->offset == -2);
  auto named = makeCommand("named", {"argv"});
  check(ctx, *named);
  assert(named->bindings()->get<FrameSize>()->size == 1);

  auto brokenInner = makeFunction("brokenInner", {"q"}, nullptr);
  auto broken = makeFunction("broken", {"p"}, brokenInner.release());
  fails(ctx, *broken, "not every path");
  // Unwinding nested frames restores global allocation; rollback reuses it.
  auto pending = unique_ptr<CompoundStmt>(block(assign("pending")));
  pending->check(ctx);
  assert(ctx.globalSlotCount() == 2);
  assert(ctx.scopes().lookup(ctx.symbols().find("pending"))->get<Offset>()->offset == 1);
  ctx.undoLog().rollback();
  assert(ctx.globalSlotCount() == 1);
  auto later = unique_ptr<CompoundStmt>(block(assign("later")));
  later->check(ctx);
  assert(ctx.scopes().lookup(ctx.symbols().find("later"))->get<Offset>()->offset == 1);
  ctx.undoLog().commit();
}

static void checkAssignmentEval() {
  UndoLog log;
  CheckContext checkCtx(log);
  EvalContext evalCtx;
  auto assignment = [&](std::ptrdiff_t offset, Literal literal) {
    auto *bindings = checkCtx.bindings().make();
    bindings->insert(Offset{offset});
    auto *target = new VarExpr("target", {});
    target->bind(checkCtx, bindings);
    return make_unique<AssignStmt>(target, new ValueExpr(literal, SrcLoc{}), SrcLoc{});
  };
  auto first = assignment(0, Literal(string("original")));
  auto replacement = assignment(0, Literal(string("replacement")));
  auto later = assignment(64, Literal(42L));
  auto local = assignment(-1, Literal(string("local")));
  log.commit();

  first->eval(evalCtx);
  assert(evalCtx.globals().size() == 1);
  assert(evalCtx.globals()[0] == Value::string("original"));
  log.commit();
  replacement->eval(evalCtx);
  replacement->eval(evalCtx); // Repeated writes do not add undo actions.
  assert(evalCtx.globals()[0] == Value::string("replacement"));
  later->eval(evalCtx); // Global storage can grow without journaling.
  assert(evalCtx.globals().size() == 65);
  assert(evalCtx.globals()[64] == Value::integer(42));
  assert(log.empty()); // Only evaluateProgram establishes a snapshot.

  {
    AR caller(1), callee(1);
    caller.vals[0] = Value::integer(7);
    evalCtx.callStack().push_back(&caller);
    evalCtx.callStack().push_back(&callee);
    local->eval(evalCtx);
    assert(callee.vals[0] == Value::string("local"));
    assert(caller.vals[0] == Value::integer(7));
    assert(log.empty()); // No undo actions may outlive these records.
    evalCtx.callStack().pop_back();
    evalCtx.callStack().pop_back();
  }
  log.rollback();

  struct FailingValue : ValueExpr {
    FailingValue() : ValueExpr(Literal(0L), {}) {}
    Value eval(EvalContext &) const override {
      throw runtime_error("RHS failed");
    }
  };
  auto *target = new VarExpr("target", {});
  target->bind(checkCtx, first->target()->bindings());
  AssignStmt failing(target, new FailingValue, {});
  log.commit();
  try {
    failing.eval(evalCtx);
    assert(false);
  } catch (const runtime_error &) {
    assert(log.empty());
    assert(evalCtx.globals()[0] == Value::string("replacement"));
  }
}

static void checkOperatorEval() {
  EvalContext ctx;
  auto integer = [](long n) { return new ValueExpr(Literal(n), SrcLoc{}); };
  auto boolean = [](bool b) { return new ValueExpr(Literal(b), SrcLoc{}); };
  struct Case { OpExpr::OpCode op; Value expected; };
  for (const auto &test : {
      Case{OpExpr::MULT, Value::integer(21)},
      Case{OpExpr::DIV, Value::integer(2)},
      Case{OpExpr::MOD, Value::integer(1)},
      Case{OpExpr::PLUS, Value::integer(10)},
      Case{OpExpr::MINUS, Value::integer(4)},
      Case{OpExpr::EQ, Value::boolean(false)},
      Case{OpExpr::NE, Value::boolean(true)},
      Case{OpExpr::LT, Value::boolean(false)},
      Case{OpExpr::LE, Value::boolean(false)},
      Case{OpExpr::GT, Value::boolean(true)},
      Case{OpExpr::GE, Value::boolean(true)}}) {
    OpExpr expr(test.op, integer(7), integer(3), {});
    assert(expr.eval(ctx) == test.expected);
  }
  OpExpr concat(OpExpr::CONCAT, new ValueExpr(Literal(string("a")), {}),
                new ValueExpr(Literal(string("b")), {}), {});
  assert(concat.eval(ctx) == Value::string("ab"));
  OpExpr neg(OpExpr::NEG, integer(-7), {});
  assert(neg.eval(ctx) == Value::integer(7));
  OpExpr nested(OpExpr::PLUS, new OpExpr(OpExpr::NEG, integer(7), {}),
                new OpExpr(OpExpr::MULT, integer(2), integer(3), {}), {});
  assert(nested.eval(ctx) == Value::integer(-1));
  for (bool b : {false, true}) {
    OpExpr invert(OpExpr::NOT, boolean(b), {});
    assert(invert.eval(ctx) == Value::boolean(!b));
  }
  OpExpr overflow(OpExpr::NEG, integer(-(long{1} << 60)), {});
  try {
    overflow.eval(ctx);
    assert(false);
  } catch (const std::out_of_range &) {}

  // Verify sequencing at the AST boundary, not just inside ValueOps.
  struct Observed : ValueExpr {
    vector<int> &order;
    int id;
    Observed(vector<int> &order, int id)
        : ValueExpr(Literal(1L), {}), order(order), id(id) {}
    Value eval(EvalContext &ctx) const override {
      order.push_back(id);
      return ValueExpr::eval(ctx);
    }
  };
  vector<int> order;
  OpExpr observed(OpExpr::PLUS, new Observed(order, 1), new Observed(order, 2), {});
  assert(observed.eval(ctx) == Value::integer(2));
  assert((order == vector<int>{1, 2}));

  // A real throwing subtree must be skipped only on short-circuit paths.
  for (auto op : {OpExpr::AND, OpExpr::OR}) {
    for (bool lhs : {false, true}) {
      OpExpr expr(op, boolean(lhs), new OpExpr(OpExpr::EQ,
          new OpExpr(OpExpr::DIV, integer(1), integer(0), {}), integer(0), {}), {});
      const bool skip = op == OpExpr::AND ? !lhs : lhs;
      try {
        Value result = expr.eval(ctx);
        assert(skip && result == Value::boolean(lhs));
      } catch (const std::domain_error &) {
        assert(!skip);
      }
      for (bool rhs : {false, true}) {
        OpExpr logical(op, boolean(lhs), boolean(rhs), {});
        assert(logical.eval(ctx) ==
               Value::boolean(op == OpExpr::AND ? lhs && rhs : lhs || rhs));
      }
    }
  }
}

static void checkAggregateEval() {
  EvalContext ctx;
  auto integer = [](long n) { return new ValueExpr(Literal(n), SrcLoc{}); };
  ListExpr emptyList(nullptr, {});
  DictExpr emptyDict(nullptr, {});
  assert(emptyList.eval(ctx) == Value::list({}));
  assert(emptyDict.eval(ctx) == Value::dict({}));
  TupleExpr nested(new vector<ExprNode *>{
      new ListExpr(new vector<ExprNode *>{integer(1),
          new OpExpr(OpExpr::PLUS, integer(1), integer(1), {})}, {}),
      new DictExpr(new vector<pair<ExprNode *, ExprNode *>>{
          {new ValueExpr(Literal(string("key")), {}), integer(3)}}, {})}, {});
  assert(nested.eval(ctx) == Value::pair(
      Value::list({Value::integer(1), Value::integer(2)}),
      Value::dict({{Value::string("key"), Value::integer(3)}})));

  struct Observed : ValueExpr {
    vector<int> &order;
    int id;
    bool fail;
    Observed(vector<int> &order, int id, bool fail = false)
        : ValueExpr(Literal(long(id)), {}), order(order), id(id), fail(fail) {}
    Value eval(EvalContext &ctx) const override {
      order.push_back(id);
      if (fail) throw runtime_error("element failed");
      return ValueExpr::eval(ctx);
    }
  };
  vector<int> order;
  ListExpr list(new vector<ExprNode *>{new Observed(order, 1), new Observed(order, 2)}, {});
  list.eval(ctx);
  assert((order == vector<int>{1, 2}));
  order.clear();
  TupleExpr tuple(new vector<ExprNode *>{new Observed(order, 1), new Observed(order, 2)}, {});
  tuple.eval(ctx);
  assert((order == vector<int>{1, 2}));
  order.clear();
  DictExpr dict(new vector<pair<ExprNode *, ExprNode *>>{
      {new Observed(order, 1), new Observed(order, 2)},
      {new Observed(order, 3), new Observed(order, 4)}}, {});
  dict.eval(ctx);
  assert((order == vector<int>{1, 2, 3, 4}));
  order.clear();
  ListExpr failing(new vector<ExprNode *>{new Observed(order, 1),
      new Observed(order, 2, true), new Observed(order, 3)}, {});
  try { failing.eval(ctx); assert(false); }
  catch (const runtime_error &) { assert((order == vector<int>{1, 2})); }

  // Equal container keys are duplicates even when independently allocated.
  DictExpr duplicate(new vector<pair<ExprNode *, ExprNode *>>{
      {new ListExpr(new vector<ExprNode *>{integer(1)}, {}), integer(2)},
      {new ListExpr(new vector<ExprNode *>{integer(1)}, {}), integer(3)}}, {});
  try { duplicate.eval(ctx); assert(false); }
  catch (const runtime_error &error) {
    assert(string(error.what()) == "Duplicate dictionary key");
  }
}

static void checkVariableEval() {
  CheckContext checkCtx;
  EvalContext evalCtx;
  AssignStmt initial(new VarExpr("x", {}), new ValueExpr(Literal(2L), {}), {});
  initial.check(checkCtx);
  initial.eval(evalCtx);
  VarExpr read("x", {});
  read.check(checkCtx);
  assert(read.eval(evalCtx) == Value::integer(2));
  AssignStmt increment(new VarExpr("x", {}),
      new OpExpr(OpExpr::PLUS, new VarExpr("x", {}),
                 new ValueExpr(Literal(1L), {}), {}), {});
  increment.check(checkCtx);
  increment.eval(evalCtx);
  assert(read.eval(evalCtx) == Value::integer(3));
  checkCtx.undoLog().commit();

  auto fn = makeFunction("f", {"p"}, returning(new VarExpr("p", {})));
  check(checkCtx, *fn);
  VarExpr local("p", {});
  local.bind(checkCtx, fn->param(0)->bindings());
  checkCtx.undoLog().commit();
  static_assert(!std::is_copy_constructible_v<EvalContext::CallGuard>);
  static_assert(!std::is_move_constructible_v<EvalContext::CallGuard>);
  Value retained;
  {
    AR callerFrame(1);
    assert(evalCtx.callStack().empty());
    EvalContext::CallGuard caller(evalCtx, callerFrame);
    caller.frame().vals[0] = Value::string("caller");
    {
      AR calleeFrame(1);
      calleeFrame.vals[0] = Value::string("callee");
      assert(evalCtx.callStack().back() == &callerFrame);
      EvalContext::CallGuard callee(evalCtx, calleeFrame);
      retained = local.eval(evalCtx);
      assert(read.eval(evalCtx) == Value::integer(3)); // Global inside a call.
    }
    assert(retained == Value::string("callee")); // Outlives its AR.
    assert(local.eval(evalCtx) == Value::string("caller"));
    try {
      AR calleeFrame(1), emptyFrame(0);
      EvalContext::CallGuard callee(evalCtx, calleeFrame);
      EvalContext::CallGuard empty(evalCtx, emptyFrame);
      throw runtime_error("unwind calls");
    } catch (const runtime_error &) {}
    assert(evalCtx.callStack().size() == 1);
    assert(evalCtx.callStack().back() == &caller.frame());
    assert(local.eval(evalCtx) == Value::string("caller"));
  }
  assert(evalCtx.callStack().empty());

  auto zero = makeFunction("zero", {}, returning(new ValueExpr(Literal(0L), {})));
  check(checkCtx, *zero);
  VarExpr call("zero", {});
  call.check(checkCtx);
  checkCtx.undoLog().commit();
  assert(call.eval(evalCtx) == Value::integer(0));
  assert(evalCtx.callStack().empty());
}

int main() {
  {
    EvalContext ctx;
    ShellWordExpr word("a shell word", {});
    assert(word.eval(ctx) == Value::string("a shell word"));
    struct StatusCmd : CmdNode {
      int status;
      int &calls;
      StatusCmd(int status, int &calls) : CmdNode({}), status(status), calls(calls) {}
      int eval(EvalContext &) const override { ++calls; return status; }
      void print(ostream &, int) const override {}
    };
    for (int status : {0, 1, 127}) {
      int calls = 0;
      CmdCondExpr condition(new StatusCmd(status, calls), {});
      assert(condition.eval(ctx) == Value::boolean(status == 0));
      assert(calls == 1);
    }
  }
  checkVariableEval();
  checkAggregateEval();
  checkOperatorEval();
  checkAssignmentEval();
  checkStorageLayout();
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

  // A checked program can now execute a literal arithmetic assignment.
  auto *sumTarget = new VarExpr("evaluatedSum", {});
  auto sumProgram = unique_ptr<CompoundStmt>(block(new AssignStmt(sumTarget,
      new OpExpr(OpExpr::PLUS, new ValueExpr(Literal(1L), {}),
                 new ValueExpr(Literal(1L), {}), {}), {})));
  checkProgram(sumProgram.get());
  const auto sumSlot = sumTarget->bindings()->get<Offset>()->offset;
  assert(evaluateProgram(sumProgram.get()) == 0);
  assert(evalContext().globals().at(sumSlot) == Value::integer(2));
  assert(::undoLog().empty());

  ctx.undoLog().commit();
}
