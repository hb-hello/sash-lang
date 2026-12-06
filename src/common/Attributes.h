#ifndef SASH_ATTRIBUTES_H
#define SASH_ATTRIBUTES_H

#include "ProgramElem.h"
#include "Type.h"
#include "Value.h"
#include <optional>
#include <span>
#include <cstddef>

/*
 * What the checker attaches to a declaration's Bindings. Bindings keys each
 * attribute by its C++ type, so a payload type used by only one attribute
 * can be stored bare; wrap a payload in a struct when another attribute
 * needs the same payload type.
 *
 *   NameKind  every declaration: what the name is. A use site cannot tell
 *             from its own node; the declaration decides.
 *   Scheme    every declaration: its type. Monomorphic for variables and
 *             commands (String * ... -> int); generalized for functions.
 *   SrcLoc    every declaration: where it was declared, for messages.
 *   ProgramElem*  source declarations: the node that declares the name.
 *                 Always stored under this base pointer type: a first
 *                 assignment target, Param, FunDefStmt, or CmdDefStmt.
 *                 Borrowed; the AST must outlive uses of the pointer.
 *   ReadOnly  names that cannot be assigned, redefined, or shadowed
 *             (built-in functions).
 *   Offset    every variable: its global or invocation-local storage slot.
 *   FrameSize all functions/commands: slots needed by each invocation.
 *   BuiltinDef built-in functions: native implementation and write-back policy.
 *              Source functions instead carry a ProgramElem* definition.
 */

enum class NameKind { VARIABLE, FUNCTION, COMMAND };

struct ReadOnly {};

// Variable storage: nonnegative offsets index globals; negative offsets
// encode local slot i as -(i + 1) in the active invocation's AR.
struct Offset {
  std::ptrdiff_t offset;
};

// Source definitions include parameters and all block/loop locals.
// Builtins receive their arity as the frame size when declared by the checker.
struct FrameSize {
  std::size_t size;
};

// The span borrows the callee AR's parameter slots. Arguments are evaluated
// left-to-right in the caller before the callee frame is pushed. Native eval
// returns normally (void uses Value{}); exceptions unwind the call guard.
// Only the first argument may be written back: when mutatesFirst is true,
// the evaluator assigns args[0] to its original variable AFTER popping the
// callee frame, through the normal writeSlot path. No write-back
// occurs on failure. resultType supplies the container tag for empty concat.
struct BuiltinDef {
  Value (*eval)(std::span<Value> args, std::optional<ValueType> resultType);
  bool mutatesFirst;
};

#endif
