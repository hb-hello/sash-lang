#ifndef SASH_EVAL_CONTEXT_H
#define SASH_EVAL_CONTEXT_H

#include "UndoLog.h"

/*
 * State threaded through eval: the values of variables (a global frame and
 * one frame per call), the call stack, and how control leaves a statement
 * (return, break, continue, the last exit code). Placeholder until the
 * evaluator is written; it reads symbols through the AST, never through a
 * CheckContext.
 */
class EvalContext {
private:
  UndoLog &undo_;

public:
  explicit EvalContext(UndoLog &undo = ::undoLog()) : undo_(undo) {}
  UndoLog &undoLog() { return undo_; }
  EvalContext(const EvalContext &) = delete;
  EvalContext &operator=(const EvalContext &) = delete;
};

class CompoundStmt;

// The context every program in this process is evaluated in: created on
// first use and kept until the process exits, so each interactive input
// runs with the global values left by the inputs before it. Independent of
// checkContext(): neither context refers to the other; both use undoLog().
EvalContext &evalContext();

// Evaluates a checked program, committing the shared checking/evaluation
// journal on success and rolling it back on failure. Returns its exit status.
int evaluateProgram(CompoundStmt *program);

#endif
