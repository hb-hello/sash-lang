#include "CheckContext.h"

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

CheckContext &checkContext() {
  // A function-local static: built on the first call (not before main, so
  // there is no static initialization order to worry about) and destroyed
  // at exit.
  static CheckContext ctx(::undoLog());
  return ctx;
}
