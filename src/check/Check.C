#include "Ast.h"
#include "Builtins.h"
#include "CheckContext.h"

#include <stdexcept>

/*
 * Semantic checks implementation
 *
 * The check phase: name resolution, scope rules, type checking, and the
 * flow checks (break placement, missing returns). It works on the stores
 * CheckContext owns. Helpers it needs are written here, in the anonymous
 * namespace. Move one into CheckContext (or a shared header) only once a
 * second file needs it. Builtins.C is the likely first: it needs error, and
 * declareBuiltins needs declare.
 *
 * Helpers to write, beyond the ones the node comments below name
 * (checkValue, checkCall, checkBlock, checkCondition, checkCmdArg,
 * returnType, inLoop, rejectReserved):
 *
 *   declare(ctx, name)
 *     Interns name (ctx.symbols().insert), and returns nullptr if the
 *     current scope already declares it (scopes().lookupLocal). Otherwise
 *     it makes a fresh Bindings (ctx.bindings().make()), inserts it in the
 *     current scope, and returns it for the caller to attach attributes.
 *
 *   lookup(ctx, name, hidden)
 *     symbols().find(name): nullptr for a name never interned. Walk the
 *     scopes from inner to outer, querying checker attributes to apply the
 *     visibility rule. After crossing a DEFINITION boundary, enclosing
 *     variables are hidden until GLOBAL, but functions and commands stay
 *     visible. Report a skipped variable through hidden, so callers can say
 *     why the name is not visible.
 *
 *   expect(ctx, actual, expected, loc, what)
 *     If types().unify(actual, expected) succeeds, return. Otherwise name
 *     both types with one printer (so a shared variable has one name in
 *     both) and error(loc, what + " has type " + actual + ", expected " +
 *     expected). The printed types may include bindings unify made before
 *     the mismatch.
 *
 *   error(loc, message)
 *     Throws runtime_error("<line>:<column>: " + message). Needs no
 *     context. Checking stops at the first error. The ScopeStack::Guard and
 *     TypeStore::LevelGuard objects being unwound close their scopes and
 *     levels, and checkProgram's transaction rolls back the input.
 *
 *   rejectReserved(ctx, name, loc)
 *     A name declared in BUILTINS (scope 0, scopes().lookupIn(0, symbol))
 *     cannot be assigned, used as a parameter, or defined as a fun or cmd.
 *
 * Always returns: whether a statement returns on every path through it,
 * for the missing-return check in FunDefStmt. The statement comments below
 * say what each one reports. How it is reported is still open: a bool
 * result from StmtNode::check, or a flag kept here during the walk.
 */

namespace {

[[noreturn]] void notYet(const char *what) {
  throw logic_error(string(what) + " is not implemented yet");
}

// Reports a check error at loc. Checking stops at the first one: the throw
// unwinds every Guard, checkProgram's transaction rolls the input back, and
// the driver prints what(). Same "line:column: message" form as yyerror.
// TODO: drop [[maybe_unused]] once a check uses it.
[[maybe_unused]] [[noreturn]] void error(const SrcLoc &loc,
                                         const string &message) {
  throw runtime_error(to_string(loc.line) + ":" + to_string(loc.column) + ": " +
                      message);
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

const Type *VarExpr::check([[maybe_unused]] CheckContext &ctx) {
  // A name used as a value. Resolve ctx.lookup(name) and query its
  // attributes. For a variable, use its shared type without instantiation.
  // Otherwise the name must
  // be a function, and a bare function name is a call with no arguments:
  // checkCall(this, {}, loc, ctx). checkCall reports a name that is not
  // visible at all, or a command, or a hidden variable of an enclosing
  // definition.
  notYet("VarExpr::check");
}

const Type *OpExpr::check([[maybe_unused]] CheckContext &ctx) {
  // Check each operand with checkValue, naming it in messages as
  // "operand of <op>" (unary) or "left/right operand of <op>"; then by
  // operator:
  //   - (unary and binary), *, /, %, +    every operand int; result int
  //   !, &&, ||                           every operand bool; result bool
  //   ++                                  both operands one container type
  //                                       cont(K,V,D,S) with fresh
  //                                       variables (strings with strings,
  //                                       lists with lists of the same
  //                                       element); result that type
  //   ==, !=, <, <=, >, >=                both operands one fresh variable
  //                                       (any type, the same on both
  //                                       sides); result bool
  // Each operand is matched with ctx.expect, so a mismatch reports the
  // operand's type and the expected one.
  notYet("OpExpr::check");
}

const Type *InvocationExpr::check([[maybe_unused]] CheckContext &ctx) {
  // The callee must be a VarExpr (only named functions can be applied):
  // error "only a named function can be applied" otherwise. Then
  // checkCall(callee, args, loc, ctx), which:
  //   1. finds the function: ctx.lookup(name); nothing visible is
  //      "undefined name" (or the hidden-variable message if lookup
  //      reported one), command bindings is "is a command; commands cannot be
  //      used in expressions", variable bindings is "is a variable, not a
  //      function";
  //   2. gets this call's function type: BuiltinChecks::callType for a
  //      built-in, else ctx.types().instantiate(scheme);
  //   3. checks the count: arity must equal the number of arguments
  //      ("'f' expects 2 arguments, found 1");
  //   4. checks each argument with checkValue and expects it to match its
  //      parameter ("argument 2 of 'f'");
  //   5. for a built-in, BuiltinChecks::checkArgs (after the count, so a
  //      missing argument is reported as a count);
  //   6. returns the function type's result.
  notYet("InvocationExpr::check");
}

const Type *ListExpr::check([[maybe_unused]] CheckContext &ctx) {
  // One fresh variable for the element type; each element is checked
  // with checkValue and expected to have it ("list element"). Result
  // List(element). An empty list keeps the element type open.
  notYet("ListExpr::check");
}

const Type *TupleExpr::check([[maybe_unused]] CheckContext &ctx) {
  // A pair: checkValue each of the two components ("pair component") and
  // return their tuple type.
  notYet("TupleExpr::check");
}

const Type *DictExpr::check([[maybe_unused]] CheckContext &ctx) {
  // Fresh variables for the key and value types; every key is expected to
  // have the first ("dictionary key") and every value the second
  // ("dictionary value"). Result Dict(key, value). {:} keeps both open.
  notYet("DictExpr::check");
}

const Type *ShellWordExpr::check([[maybe_unused]] CheckContext &ctx) {
  // A shell word is literal text: String.
  notYet("ShellWordExpr::check");
}

const Type *CaptureExpr::check([[maybe_unused]] CheckContext &ctx) {
  // $(cmd): check the command; the captured output is a String.
  notYet("CaptureExpr::check");
}

const Type *CmdCondExpr::check([[maybe_unused]] CheckContext &ctx) {
  // A command used as a condition: check the command; its success is the
  // truth value, so bool.
  notYet("CmdCondExpr::check");
}

// ---------------------------------------------------------------------------
// Statements

void CompoundStmt::check(CheckContext &ctx) {
  // Check each statement in order. Opens no scope: the enclosing node
  // (checkProgram, a definition, an if or while) decides that.
  for (auto &stmt : stmts_)
    stmt->check(ctx);
}

void AssignStmt::check([[maybe_unused]] CheckContext &ctx) {
  // 1. The value first, with checkValue ("the right-hand side"), so
  //    `x = x + 1` needs an x that already exists.
  // 2. rejectReserved(target name).
  // 3. ctx.lookup(name):
  //    - nothing visible (including a hidden variable of an enclosing
  //      definition): ctx.declare(name) in the current scope; attach variable,
  //      source-location, and type attributes;
  //    - function bindings or command bindings: error "cannot assign to
  //    function/command";
  //    - read-only variable bindings (argv): error "variable '<name>' is
  //    read-only";
  //    - variable bindings: expect the value's type to match the variable's
  //    ("the
  //      value assigned to '<name>'").

  value_->check(ctx);
  notYet("AssignStmt::check");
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
  //       monomorphic, so the body can call itself and recursive calls
  //       share one type. rejectReserved first. If the current scope
  //       already has the name (scopes().lookupLocal): a function gets a new
  //       Bindings collection with the new scheme and location (earlier
  //       uses keep the old collection); any other kind is
  //       "already defined as a <kind> in this scope";
  //    c. a DEFINITION scope Guard with the function bindings as owner;
  //       declare each parameter with variable attributes (rejectReserved;
  //       declare returning nullptr means "duplicate parameter");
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
  //     command attributes to the declaration.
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
  //     checkValue, expected to be a String.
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
