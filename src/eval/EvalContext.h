#ifndef SASH_EVAL_CONTEXT_H
#define SASH_EVAL_CONTEXT_H

#include "AR.h"
#include "CmdRunner.h"

#include <cassert>
#include <cstdlib>
#include <csignal>
#include <vector>

/*
 * State threaded through eval: the values of variables (a global frame and
 * one frame per call), the call stack, and how control leaves a statement
 * (return, break, continue, the last exit code). Placeholder until the
 * evaluator is written; it reads symbols through the AST, never through a
 * CheckContext.
 */
class EvalContext {
private:
  std::vector<Value> globals_;
  // Non-owning, oldest call first. Pop each pointer before its AR dies.
  std::vector<AR *> callStack_;
  CmdRunner cmdRunner_;
  // Status of the last complete command run (a command statement or
  // condition); 0 before any.
  int lastStatus_ = 0;
  volatile std::sig_atomic_t sigint_ = 0;

  static const char *cmdRootDirFromEnv() {
    const char *root = std::getenv("SASH_CMD_ROOT_DIR");
    return root && *root ? root : "/";
  }

public:
  struct Interrupted {
    std::string message = "evaluation interrupted; current input discarded";
  };
  // The signal handler only sets this flag; unwinding happens in eval.
  void requestInterrupt() noexcept { sigint_ = 1; }
  bool interrupted() const noexcept { return sigint_ != 0; }
  void clearInterrupt() noexcept { sigint_ = 0; }
  void checkInterrupt() const {
    if (interrupted()) throw Interrupted{};
  }
  EvalContext() : cmdRunner_(cmdRootDirFromEnv()) {}
  CmdRunner &cmdRunner() { return cmdRunner_; }
  const CmdRunner &cmdRunner() const { return cmdRunner_; }
  int lastStatus() const { return lastStatus_; }
  void setLastStatus(int status) { lastStatus_ = status; }
  std::vector<Value> &globals() { return globals_; }
  const std::vector<Value> &globals() const { return globals_; }
  std::vector<AR *> &callStack() { return callStack_; }
  const std::vector<AR *> &callStack() const { return callStack_; }

  // Pushes an already prepared AR, then pops it on scope exit. The caller
  // owns the AR; both it and the context must outlive the nested guard.
  class CallGuard {
    EvalContext &ctx_;
    AR &frame_;

  public:
    CallGuard(EvalContext &ctx, AR &frame)
        : ctx_(ctx), frame_(frame) {
      ctx_.callStack_.push_back(&frame_);
    }
    ~CallGuard() {
      assert(!ctx_.callStack_.empty() && ctx_.callStack_.back() == &frame_);
      ctx_.callStack_.pop_back();
    }
    CallGuard(const CallGuard &) = delete;
    CallGuard &operator=(const CallGuard &) = delete;
    CallGuard(CallGuard &&) = delete;
    CallGuard &operator=(CallGuard &&) = delete;

    AR &frame() { return frame_; }
    const AR &frame() const { return frame_; }
  };

  EvalContext(const EvalContext &) = delete;
  EvalContext &operator=(const EvalContext &) = delete;
};

class CompoundStmt;

// The context every program in this process is evaluated in: created on
// first use and kept until the process exits, so each interactive input
// runs with the global values left by the inputs before it. Independent of
// checkContext(): neither context refers to the other.
EvalContext &evalContext();

// Evaluates a checked program, committing the shared checking/evaluation
// journal on success and rolling it back on failure. One snapshot restores
// globals before checker rollback; local frames unwind normally. Snapshot
// creation/registration failures also roll back checking. Returns exit status.
int evaluateProgram(CompoundStmt *program);

#endif
