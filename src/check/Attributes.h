#ifndef SASH_ATTRIBUTES_H
#define SASH_ATTRIBUTES_H

#include "ProgramElem.h"
#include "Type.h"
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
 *   FrameSize source functions/commands: slots needed by each invocation.
 */

enum class NameKind { VARIABLE, FUNCTION, COMMAND };

struct ReadOnly {};

// Variable storage: nonnegative offsets index globals; negative offsets
// encode local slot i as -(i + 1) in the active invocation's AR.
struct Offset {
  std::ptrdiff_t offset;
};

// Attached to function/command bindings after checking their bodies.
// Includes parameters and all locals, including block and loop locals.
struct FrameSize {
  std::size_t size;
};

#endif
