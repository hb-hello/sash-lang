#include "CheckContext.h"

#include "Ast.h"

/*
 * The check session: building the context, keeping one for the process,
 * and running each input in a transaction. The checking rules are in
 * Check.C.
 */

CheckContext::CheckContext() {
  // All stores are already constructed when this body runs. GLOBAL stays
  // open for the life of the context; every program is checked in it.
  // TODO: built-ins (a BUILTINS scope below GLOBAL, or another way).
  scopes_.enter(ScopeKind::GLOBAL);
}

CheckContext &checkContext() {
  // A function-local static: built on the first call (not before main, so
  // there is no static initialization order to worry about) and destroyed
  // at exit.
  static CheckContext ctx;
  return ctx;
}

void checkProgram(CompoundStmt *program) {
  // One transaction per call, so per parsed input: a whole script, or one
  // complete interactive input. If check throws, the Transaction's
  // destructor rolls back everything this input added as the error
  // propagates to the driver, which prints it.
  CheckContext &ctx = checkContext();
  UndoLog::Transaction transaction(ctx.undoLog());
  program->check(ctx);
  transaction.commit();
}
