#ifndef SASH_CHECK_CONTEXT_H
#define SASH_CHECK_CONTEXT_H

#include "Bindings.h"
#include "Scopes.h"
#include "Symbol.h"
#include "Type.h"
#include "UndoLog.h"

#include <cstddef>
#include <vector>

class CompoundStmt;

/*
 * The state the check phase builds up and keeps from one input to the next.
 * A plain owner: it holds no checking rules of its own. Those live in Check.C
 * and work on the stores through the accessors below.
 *
 *   undoLog()   the journal. Checking and evaluation share one transaction,
 *               so a check error undoes everything that input added: type
 *               variable bindings, declarations, and attributes.
 *   symbols()   interned names. Not journaled: interning a name declares
 *               nothing, so names stay even when a check fails.
 *   types()     every Type, plus unification and generalization.
 *   bindings()  the attribute collections that declarations attach to.
 *   scopes()    the scope stack: GLOBAL, then whatever the check of a
 *               definition or block opens on top of it.
 *   FrameGuard  pushes a temporary slot counter for a function or command.
 *               allocateOffset() uses its top, or persistent global slots.
 *
 * The checked AST keeps pointers into these stores, and the evaluator reads
 * them through the AST, never through this object. So a context must outlive
 * every program checked in it; checkContext() keeps one for the process.
 *
 * localUndo_ outlives the stores. A supplied shared log must also outlive
 * the context. Settle pending changes before destroying the context.
 */
class CheckContext {
private:
  UndoLog localUndo_;
  UndoLog &undo_;
  SymbolStore symbols_;
  TypeStore types_{undo_};
  BindingsStore bindings_{undo_};
  ScopeStack scopes_{undo_};
  std::size_t globalSlotCount_ = 0;
  std::vector<std::size_t> localSlotCounts_;

public:
  // Opens GLOBAL, the scope every program is checked in.
  CheckContext();
  explicit CheckContext(UndoLog &undo);
  CheckContext(const CheckContext &) = delete;
  CheckContext &operator=(const CheckContext &) = delete;

  UndoLog &undoLog() { return undo_; }
  SymbolStore &symbols() { return symbols_; }
  const SymbolStore &symbols() const { return symbols_; }
  TypeStore &types() { return types_; }
  const TypeStore &types() const { return types_; }
  BindingsStore &bindings() { return bindings_; }
  ScopeStack &scopes() { return scopes_; }
  const ScopeStack &scopes() const { return scopes_; }

  // Global allocation persists across inputs and is journaled. Definition
  // counters are temporary; blocks and loops share the top counter.
  std::ptrdiff_t allocateOffset();
  std::size_t globalSlotCount() const { return globalSlotCount_; }

  class FrameGuard {
    CheckContext &ctx_;

  public:
    explicit FrameGuard(CheckContext &ctx);
    ~FrameGuard();
    FrameGuard(const FrameGuard &) = delete;
    FrameGuard &operator=(const FrameGuard &) = delete;
    // Read while this frame is on top (nested definitions have returned).
    std::size_t size() const;
  };
};

// The context every program in this process is checked in. It is created
// on first use and kept until the process exits, so each interactive input
// is checked against everything checked before it.
CheckContext &checkContext();

// Checks program in checkContext(), against everything checked before it.
// On a check error, the input's changes are undone and the error propagates
// to the driver, which prints it. Success leaves changes pending for
// evaluation; check-only callers must explicitly commit or roll back.
void checkProgram(CompoundStmt *program);

#endif
