#include "CheckContext.h"

#include <cassert>
#include <limits>
#include <stdexcept>

/*
 * The check session: building the context, keeping one for the process,
 * with the checking entry point and transactions in Check.C.
 */

CheckContext::CheckContext() : undo_(localUndo_) {
  // All stores are already constructed when this body runs. GLOBAL stays
  // open for the life of the context; every program is checked in it.
  scopes_.enter(ScopeKind::GLOBAL);
}

CheckContext::CheckContext(UndoLog &undo) : undo_(undo) {
  scopes_.enter(ScopeKind::GLOBAL);
}

std::ptrdiff_t CheckContext::allocateOffset() {
  const bool local = !localSlotCounts_.empty();
  const std::size_t slot = local ? localSlotCounts_.back() : globalSlotCount_;
  if (slot >= static_cast<std::size_t>(
                  std::numeric_limits<std::ptrdiff_t>::max()))
    throw std::overflow_error("Too many variable slots");
  if (local) {
    ++localSlotCounts_.back();
    return -static_cast<std::ptrdiff_t>(slot) - 1;
  }
  undo_.assign(globalSlotCount_, slot + 1);
  return static_cast<std::ptrdiff_t>(slot);
}

CheckContext::FrameGuard::FrameGuard(CheckContext &ctx) : ctx_(ctx) {
  ctx_.localSlotCounts_.push_back(0);
}

CheckContext::FrameGuard::~FrameGuard() {
  ctx_.localSlotCounts_.pop_back();
}

std::size_t CheckContext::FrameGuard::size() const {
  assert(!ctx_.localSlotCounts_.empty());
  return ctx_.localSlotCounts_.back();
}

CheckContext &checkContext() {
  // A function-local static: built on the first call (not before main, so
  // there is no static initialization order to worry about) and destroyed
  // at exit.
  static CheckContext ctx(::undoLog());
  return ctx;
}
