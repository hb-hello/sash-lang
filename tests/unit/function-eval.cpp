#include "Ast.h"
#include "Attributes.h"
#include "CheckContext.h"
#include "EvalContext.h"
#include "EvalHelpers.h"

#include <cassert>
#include <memory>
#include <vector>

static VarExpr *var(const string &name) { return new VarExpr(name, {}); }
struct ObservedVar : VarExpr {
  std::vector<std::uint64_t> &addresses;
  ObservedVar(const string &name, std::vector<std::uint64_t> &out)
      : VarExpr(name, {}), addresses(out) {}
  Value eval(EvalContext &ctx) const override {
    Value value = VarExpr::eval(ctx);
    addresses.push_back(value.payload());
    return value;
  }
};
static ValueExpr *integer(long n) { return new ValueExpr(Literal(n), {}); }
static ValueExpr *text(const string &s) { return new ValueExpr(Literal(s), {}); }
static OpExpr *op(OpExpr::OpCode code, ExprNode *a, ExprNode *b) {
  return new OpExpr(code, a, b, {});
}
static InvocationExpr *call(const string &name, vector<ExprNode *> args = {}) {
  return new InvocationExpr(var(name), new vector<ExprNode *>(std::move(args)), {});
}
static AssignStmt *assign(const string &name, ExprNode *value) {
  return new AssignStmt(var(name), value, {});
}
static ReturnStmt *ret(ExprNode *value = nullptr) { return new ReturnStmt(value, {}); }
static ExprStmt *discard(ExprNode *value) { return new ExprStmt(value, {}); }
static CompoundStmt *block(std::initializer_list<StmtNode *> stmts) {
  return new CompoundStmt(new vector<StmtNode *>(stmts), {});
}
static FunDefStmt *def(const string &name, std::initializer_list<string> names,
                       CompoundStmt *body) {
  auto *params = new vector<Param *>;
  for (const auto &name : names) params->push_back(new Param(name, {}));
  return new FunDefStmt(name, params, body, {});
}

int main() {
  // Native dispatch uses its binding, supports more than three arguments,
  // and runs with its own frame active. No source definition/name is needed.
  {
    CheckContext checked;
    auto *native = checked.bindings().make();
    native->insert(Scheme::monomorphic(checked.types().funOf(
        std::vector<const Type *>(4, checked.types().intType()),
        checked.types().intType())));
    native->insert(FrameSize{4});
    native->insert(BuiltinDef{
        [](std::span<Value> args, std::optional<ValueType>) {
          assert(evalContext().callStack().size() == 1);
          assert(evalContext().callStack().back()->vals.get() == args.data());
          assert(args.size() == 4);
          return args[3];
        }, false});
    vector<unique_ptr<ExprNode>> args;
    for (int n = 1; n <= 4; ++n) args.emplace_back(integer(n));
    assert(runDef(evalContext(), native, args) == Value::integer(4));
    assert(evalContext().callStack().empty());
    checked.undoLog().commit();
  }

  // Keep every source definition alive while its bindings remain visible.
  vector<unique_ptr<CompoundStmt>> programs;
  auto run = [&](CompoundStmt *program) {
    programs.emplace_back(program);
    checkProgram(program);
    assert(evaluateProgram(program) == 0);
    assert(evalContext().callStack().empty());
    assert(undoLog().empty());
  };
  auto global = [](const string &name) {
    const auto *symbol = checkContext().symbols().find(name);
    const auto *bindings = checkContext().scopes().lookup(symbol);
    return evalContext().globals().at(bindings->get<Offset>()->offset);
  };

  run(block({
      assign("sideEffect", integer(0)),
      def("zero", {}, block({ret(integer(7)), assign("sideEffect", integer(99))})),
      def("identity", {"value"}, block({ret(var("value"))})),
      def("outer", {"value"}, block({
          def("inner", {"arg"}, block({ret(op(OpExpr::PLUS, var("arg"), integer(1)))})),
          assign("saved", call("inner", {var("value")})),
          ret(op(OpExpr::PLUS, var("saved"), var("value")))})),
      assign("bare", var("zero")),
      assign("explicitCall", call("zero")),
      assign("nested", call("outer", {integer(10)})),
      assign("returnedString", call("identity", {text("owned")}))}));
  assert(global("bare") == Value::integer(7));
  assert(global("explicitCall") == Value::integer(7));
  assert(global("sideEffect") == Value::integer(0)); // Return skips the tail.
  assert(global("nested") == Value::integer(21));
  assert(global("returnedString") == Value::string("owned"));

  // Conditions run once; only the selected branch executes. Elif is a
  // nested IfStmt, and returns propagate through either branch to the call.
  run(block({
      assign("conditionCalls", integer(0)),
      def("condition", {"n"}, block({
          assign("conditionCalls", op(OpExpr::PLUS, var("conditionCalls"), integer(1))),
          ret(op(OpExpr::LT, var("n"), integer(0)))})),
      def("classify", {"n"}, block({
          new IfStmt(call("condition", {var("n")}), block({ret(integer(-1))}),
              new IfStmt(op(OpExpr::EQ, var("n"), integer(0)),
                  block({ret(integer(0))}), block({ret(integer(1))}), {}), {}),
          discard(op(OpExpr::DIV, integer(1), integer(0)))})),
      assign("negativeBranch", call("classify", {integer(-5)})),
      assign("zeroBranch", call("classify", {integer(0)})),
      assign("positiveBranch", call("classify", {integer(5)})),
      new IfStmt(new ValueExpr(Literal(false), {}),
          block({discard(op(OpExpr::DIV, integer(1), integer(0)))}), nullptr, {}),
      new IfStmt(new ValueExpr(Literal(true), {}), block({}),
          block({discard(op(OpExpr::DIV, integer(1), integer(0)))}), {})}));
  assert(global("negativeBranch") == Value::integer(-1));
  assert(global("zeroBranch") == Value::integer(0));
  assert(global("positiveBranch") == Value::integer(1));
  assert(global("conditionCalls") == Value::integer(3));

  // Loop bodies update the current frame; conditions see those changes.
  // Initially false loops skip the body, and returns unwind out of loops.
  run(block({
      def("countDown", {"n"}, block({
          assign("iterations", integer(0)),
          new WhileStmt(op(OpExpr::GT, var("n"), integer(0)), block({
              assign("iterations", op(OpExpr::PLUS, var("iterations"), integer(1))),
              assign("n", op(OpExpr::MINUS, var("n"), integer(1)))}), {}),
          ret(var("iterations"))})),
      def("returnFromLoop", {"n"}, block({
          new WhileStmt(op(OpExpr::GT, var("n"), integer(0)),
              block({ret(var("n")), discard(op(OpExpr::DIV, integer(1), integer(0)))}), {}),
          ret(integer(0))})),
      assign("loopIterations", call("countDown", {integer(4)})),
      assign("loopReturn", call("returnFromLoop", {integer(7)})),
      new WhileStmt(new ValueExpr(Literal(false), {}),
          block({discard(op(OpExpr::DIV, integer(1), integer(0)))}), {})}));
  assert(global("loopIterations") == Value::integer(4));
  assert(global("loopReturn") == Value::integer(7));

  // Recursion via short-circuiting works without requiring IfStmt evaluation.
  run(block({def("recurse", {"n"}, block({ret(op(OpExpr::OR,
      op(OpExpr::EQ, var("n"), integer(0)),
      op(OpExpr::AND, call("recurse", {op(OpExpr::MINUS, var("n"), integer(1))}),
         op(OpExpr::GT, var("n"), integer(0)))))})),
      assign("recursiveResult", call("recurse", {integer(12)}))}));
  assert(global("recursiveResult") == Value::boolean(true));

  // Arguments run left-to-right in the caller; parameters own value copies.
  run(block({assign("counter", integer(0)),
      def("tick", {}, block({assign("counter", op(OpExpr::PLUS, var("counter"), integer(1))),
                             ret(var("counter"))})),
      def("digits", {"a", "b"}, block({ret(op(OpExpr::PLUS,
          op(OpExpr::MULT, var("a"), integer(10)), var("b")))})),
      assign("ordered", call("digits", {var("tick"), var("tick")})),
      assign("original", new ListExpr(new vector<ExprNode *>{integer(1)}, {})),
      def("extend", {"xs"}, block({discard(call("push", {var("xs"), integer(2)})), ret(var("xs"))})),
      assign("extended", call("extend", {var("original")})),
      discard(call("push", {var("original"), integer(3)})),
      assign("removed", call("pop", {var("original")})),
      assign("length", call("len", {var("extended")})),
      def("nothing", {}, block({ret()})), discard(var("nothing"))}));
  assert(global("ordered") == Value::integer(12));
  assert(global("counter") == Value::integer(2));
  assert(global("original") == Value::list({Value::integer(1)}));
  assert(global("extended") == Value::list({Value::integer(1), Value::integer(2)}));
  assert(global("removed") == Value::integer(3));
  assert(global("length") == Value::integer(2));

  // The builtin evaluates nested arguments in the caller, then writes back
  // to a local beyond slot zero after restoring that caller's frame.
  run(block({def("nativeNested", {"n", "xs"}, block({
      discard(call("insert", {var("xs"), call("identity", {var("n")}),
                               call("identity", {integer(8)})})),
      ret(var("xs"))})),
      assign("nativeNestedResult", call("nativeNested", {integer(0), var("original")}))}));
  assert(global("nativeNestedResult") ==
         Value::list({Value::integer(8), Value::integer(1)}));

  // A native exception unwinds both frames and rolls back earlier writes.
  run(block({def("nativeFailure", {"xs"}, block({
      discard(call("push", {var("original"), integer(9)})),
      ret(call("pop", {var("xs")}))}))}));
  try {
    run(block({discard(call("nativeFailure", {new ListExpr(nullptr, {})}))}));
    assert(false);
  } catch (const std::out_of_range &) {}
  assert(evalContext().callStack().empty());
  assert(undoLog().empty());
  assert(global("original") == Value::list({Value::integer(1)}));

  // Later constraints resolve the empty concat's result type before evaluation.
  run(block({assign("emptyText", op(OpExpr::CONCAT,
      call("concat", {new ListExpr(nullptr, {})}), text("")))}));
  assert(global("emptyText") == Value::string(""));

  // Passing a writable variable to a builtin must not itself force a copy.
  // Local containers have no global rollback snapshot retaining ownership.
  std::vector<std::uint64_t> addresses;
  run(block({def("growUnique", {}, block({
      assign("localList", new ListExpr(nullptr, {})),
      discard(call("push", {new ObservedVar("localList", addresses), integer(1)})),
      discard(call("push", {new ObservedVar("localList", addresses), integer(2)})),
      ret(new ObservedVar("localList", addresses))})),
      assign("uniqueResult", call("growUnique"))}));
  assert(addresses.size() == 3 && addresses[0] == addresses[1] &&
         addresses[1] == addresses[2]);
  assert(global("uniqueResult") == Value::list({Value::integer(1), Value::integer(2)}));

  // A call remains bound to its original definition across redefinitions.
  run(block({def("version", {}, block({ret(integer(1))})),
      def("oldCaller", {}, block({ret(var("version"))})),
      def("version", {}, block({ret(integer(2))})),
      assign("oldVersion", var("oldCaller")), assign("newVersion", var("version"))}));
  assert(global("oldVersion") == Value::integer(1));
  assert(global("newVersion") == Value::integer(2));

  // A later argument can fail before the callee is pushed. The caller frame
  // and earlier argument side effects must still unwind and roll back.
  run(block({def("argumentFailure", {"x"}, block({ret(call("digits", {
      op(OpExpr::PLUS, var("x"), var("tick")),
      op(OpExpr::DIV, integer(1), integer(0))}))}))}));
  try {
    run(block({assign("failedArgument", call("argumentFailure", {integer(5)}))}));
    assert(false);
  } catch (const std::domain_error &) {}
  assert(evalContext().callStack().empty());
  assert(undoLog().empty());
  assert(global("counter") == Value::integer(2));
  assert(!checkContext().scopes().lookup(checkContext().symbols().find("failedArgument")));

  run(block({def("explode", {"xs"}, block({
      discard(call("push", {var("xs"), integer(8)})),
      discard(call("push", {var("original"), integer(9)})),
      ret(op(OpExpr::DIV, integer(1), integer(0)))})),
      def("wrapper", {"xs"}, block({ret(call("explode", {var("xs")}))}))}));
  const auto slotsBefore = checkContext().globalSlotCount();
  const auto globalsBefore = evalContext().globals().size();
  try {
    run(block({assign("failedResult", call("wrapper", {var("original")}))}));
    assert(false);
  } catch (const std::domain_error &) {}
  assert(evalContext().callStack().empty());
  assert(undoLog().empty());
  assert(checkContext().globalSlotCount() == slotsBefore);
  assert(evalContext().globals().size() == globalsBefore);
  assert(global("original") == Value::list({Value::integer(1)}));
  assert(!checkContext().scopes().lookup(checkContext().symbols().find("failedResult")));
  // Repeated writes and new slots restore as one snapshot, before any
  // checker undo actions run. The saved vector also owns old container values.
  const auto savedGlobals = evalContext().globals();
  auto failed = unique_ptr<CompoundStmt>(block({
      assign("counter", integer(100)),
      assign("counter", integer(200)),
      assign("snapshotNewSlot", integer(300)),
      discard(call("push", {var("original"), integer(400)})),
      discard(op(OpExpr::DIV, integer(1), integer(0)))}));
  checkProgram(failed.get());
  bool restoredBeforeChecker = false;
  undoLog().record([&]() noexcept {
    assert(evalContext().globals() == savedGlobals);
    restoredBeforeChecker = true;
  });
  try {
    evaluateProgram(failed.get());
    assert(false);
  } catch (const std::domain_error &) {}
  assert(restoredBeforeChecker);
  assert(undoLog().empty());
  assert(evalContext().globals() == savedGlobals);
  assert(checkContext().globalSlotCount() == slotsBefore);
  assert(!checkContext().scopes().lookup(checkContext().symbols().find("snapshotNewSlot")));

  run(block({assign("afterFailure", call("outer", {integer(3)}))}));
  assert(global("afterFailure") == Value::integer(7));
}
