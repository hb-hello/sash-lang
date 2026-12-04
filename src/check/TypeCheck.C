#include "Ast.h"
#include "Builtins.h"
#include "TypeContext.h"

#include <stdexcept>

/*
 * Type checking for every AST node. Stubs: every typeCheck throws until it
 * is written. The comments in each say what it does.
 *
 * Scope rules: the program is checked in GLOBAL; each then and else body
 * gets a BLOCK scope, each while body a LOOP scope, and a fun or cmd one
 * DEFINITION scope shared by its parameters and body. CompoundStmt never opens
 * a scope: its parent decides. Every scope that closes is opened with a
 * ScopeStack::Guard, and every definition's type level raised with a
 * TypeStore::LevelGuard, so an error leaves nothing open.
 *
 * Names: the first assignment to a name not visible anywhere declares it in
 * the current scope; later assignments must keep its type. Variables,
 * functions and commands share one namespace. A fun or cmd sees only its
 * own variables and the global ones (TypeContext::lookup). Built-in names
 * are reserved. A fun or cmd can be redefined in the same scope: later uses
 * see the new definition, uses already checked keep the old one.
 *
 * Helpers to write here, as static functions (if needed):
 *   checkValue(expr, ctx, what)   typeCheck expr; error "<what> produces no
 *                                 value" if its type resolves to void
 *   checkCmdArg(arg, ctx, redirect)
 *                                 a command argument (or redirection
 *                                 target) must be a String: see
 *                                 PrimitiveCmd
 *   checkCall(callee, args, loc, ctx)
 *                                 a call of a named function: see
 *                                 InvocationExpr
 *   checkBlock(body, kind, ctx)   check body in a new scope of this kind,
 *                                 return alwaysReturns()
 *   checkCondition(cond, ctx)     checkValue, then expect bool
 *   rejectReserved(name, loc, ctx)
 *                                 error "cannot redefine reserved name" if
 *                                 ctx.isReserved(name)
 *   returnType(ctx), inCommand(ctx), inLoop(ctx)
 *                                 the queries over the scope stack that
 *                                 used to be TypeContext members (see
 *                                 TypeContext.h)
 */

namespace {

[[noreturn]] void notYet(const char *what) {
  throw logic_error(string(what) + " is not implemented yet");
}

} // namespace

// ---------------------------------------------------------------------------
// Expressions

const Type *ValueExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // By the value's tag: int for INT_VALUE, a String for STRING_VALUE
  // (ctx.types().stringType()), bool for BOOL_VALUE.
  notYet("ValueExpr::typeCheck");
}

const Type *VarExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // A name used as a value. Resolve ctx.lookup(name) and query its
  // attributes. For a variable, use its shared type without instantiation.
  // Otherwise the name must
  // be a function, and a bare function name is a call with no arguments:
  // checkCall(this, {}, loc, ctx). checkCall reports a name that is not
  // visible at all, or a command, or a hidden variable of an enclosing
  // definition.
  notYet("VarExpr::typeCheck");
}

const Type *OpExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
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
  notYet("OpExpr::typeCheck");
}

const Type *InvocationExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // The callee must be a VarExpr (only named functions can be applied):
  // error "only a named function can be applied" otherwise. Then
  // checkCall(callee, args, loc, ctx), which:
  //   1. finds the function: ctx.lookup(name); nothing visible is
  //      "undefined name" (or the hidden-variable message if lookup
  //      reported one), command bindings is "is a command; commands cannot be used
  //      in expressions", variable bindings is "is a variable, not a function";
  //   2. gets this call's function type: BuiltinChecks::callType for a
  //      built-in, else ctx.types().instantiate(scheme);
  //   3. checks the count: arity must equal the number of arguments
  //      ("'f' expects 2 arguments, found 1");
  //   4. checks each argument with checkValue and expects it to match its
  //      parameter ("argument 2 of 'f'");
  //   5. for a built-in, BuiltinChecks::checkArgs (after the count, so a
  //      missing argument is reported as a count);
  //   6. returns the function type's result.
  notYet("InvocationExpr::typeCheck");
}

const Type *ListExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // One fresh variable for the element type; each element is checked
  // with checkValue and expected to have it ("list element"). Result
  // List(element). An empty list keeps the element type open.
  notYet("ListExpr::typeCheck");
}

const Type *TupleExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // A pair: checkValue each of the two components ("pair component") and
  // return their tuple type.
  notYet("TupleExpr::typeCheck");
}

const Type *DictExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // Fresh variables for the key and value types; every key is expected to
  // have the first ("dictionary key") and every value the second
  // ("dictionary value"). Result Dict(key, value). {:} keeps both open.
  notYet("DictExpr::typeCheck");
}

const Type *ShellWordExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // A shell word is literal text: String.
  notYet("ShellWordExpr::typeCheck");
}

const Type *CaptureExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // $(cmd): check the command; the captured output is a String.
  notYet("CaptureExpr::typeCheck");
}

const Type *CmdCondExpr::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // A command used as a condition: check the command; its success is the
  // truth value, so bool.
  notYet("CmdCondExpr::typeCheck");
}

// ---------------------------------------------------------------------------
// Statements

void CompoundStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // Check each statement in order, resetting setAlwaysReturns(false)
  // before each one; the sequence always returns if any statement does
  // (what follows it is unreachable). Set alwaysReturns to that at the
  // end. Opens no scope.
  notYet("CompoundStmt::typeCheck");
}

void AssignStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // 1. The value first, with checkValue ("the right-hand side"), so
  //    `x = x + 1` needs an x that already exists.
  // 2. rejectReserved(target name).
  // 3. ctx.lookup(name):
  //    - nothing visible (including a hidden variable of an enclosing
  //      definition): ctx.declare(name) in the current scope; attach variable,
  //      source-location, and type attributes;
  //    - function bindings or command bindings: error "cannot assign to function/command";
  //    - read-only variable bindings (argv): error "variable '<name>' is read-only";
  //    - variable bindings: expect the value's type to match the variable's ("the
  //      value assigned to '<name>'").
  notYet("AssignStmt::typeCheck");
}

void ExprStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // (expr) as a statement: check the expression; its value, if any, is
  // dropped, so a void result (push ...) is fine here.
  notYet("ExprStmt::typeCheck");
}

void ReturnStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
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
  notYet("ReturnStmt::typeCheck");
}

void CmdStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // A command as a statement: check the command.
  notYet("CmdStmt::typeCheck");
}

void IfStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // checkCondition. Then checkBlock(then, BLOCK) and, if there is an else
  // part, checkBlock(else, BLOCK): separate scopes, so a variable first
  // assigned in one branch is not visible in the other or after the if.
  // An elif is an IfStmt as the else part and nests the same way.
  // Always returns only if both branches do (no else: never).
  notYet("IfStmt::typeCheck");
}

void WhileStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // checkCondition, then checkBlock(body, LOOP): the LOOP scope is what
  // makes break and continue legal inside. The body may run zero times,
  // so a while never counts as always returning.
  notYet("WhileStmt::typeCheck");
}

void BreakStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // inLoop(ctx): walking outward from the current scope, a LOOP scope
  // comes before any DEFINITION scope (a loop around a fun's definition
  // does not count inside its body). Otherwise "break outside a loop".
  notYet("BreakStmt::typeCheck");
}

void ContinueStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // As BreakStmt: "continue outside a loop" unless inLoop(ctx).
  notYet("ContinueStmt::typeCheck");
}

void FunDefStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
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
  notYet("FunDefStmt::typeCheck");
}

void CmdDefStmt::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // Like FunDefStmt, with these differences:
  //   - every parameter is a String and the result int (an exit code), so
  //     the type is String * ... -> int and never generalized; attach
  //     command attributes to the declaration.
  //   - a parameter named argv is an error ("'argv' is reserved in
  //     commands");
  //   - after the parameters, declare argv with read-only variable
  //     attributes and type List(String), holding every argument;
  //   - return is optional, so there is no missing-return check.
  notYet("CmdDefStmt::typeCheck");
}

// ---------------------------------------------------------------------------
// Commands

void PrimitiveCmd::typeCheck([[maybe_unused]] TypeContext &ctx) {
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
  notYet("PrimitiveCmd::typeCheck");
}

void OpCmd::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // Pipe, &&, || and &: check each operand command.
  notYet("OpCmd::typeCheck");
}

void FileRedirCmd::typeCheck([[maybe_unused]] TypeContext &ctx) {
  // Check the command, then the file with checkCmdArg as a redirection
  // target: the same rules as a command argument, except that a bare
  // integer literal is not a file name and must be a String like any
  // other expression ("redirection target").
  notYet("FileRedirCmd::typeCheck");
}
