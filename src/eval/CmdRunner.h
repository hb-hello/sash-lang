#ifndef SASH_CMD_RUNNER_H
#define SASH_CMD_RUNNER_H

#include "Value.h"

#include <functional>
#include <string>
#include <vector>

#include <sys/types.h>

/*
 * Runs commands in child processes: the only part of eval that forks or
 * execs. It knows processes, not evaluation: the caller supplies prepared
 * words or callbacks. Pipeline and background callbacks also evaluate their
 * operands in the child. A waited-for run returns an exit status: the
 * child's own, or 128 + signal if it was killed.
 *
 * There is no job control. Background children are only remembered so that
 * reapBackground can collect them (discarding their status) and they do not
 * stay zombies. Polling known pids, rather than waitpid(-1), never takes the
 * status of a foreground child that someone else is about to wait for.
 */
class CmdRunner {
private:
  // Prefix for absolute command names (SASH_CMD_ROOT_DIR); "/" for none.
  std::string rootDir_;
  // Background children started by this process and not yet collected.
  std::vector<pid_t> background_;

  // Forks and runs child() in the child process, which then exits with the
  // low 8 bits of its result; returns the child's pid. An exception escaping
  // child() is printed and gives 1. Throws if fork fails.
  pid_t startChild(const std::function<int()> &child);
  // Waits for a started child and returns its status. Throws if waitpid
  // fails.
  int waitChild(pid_t pid);
  int runPipelineStage(const std::vector<std::function<int()>> &stages,
                       size_t index);

public:
  // Throws std::system_error unless rootDir is an existing directory.
  explicit CmdRunner(std::string rootDir);
  const std::string &rootDir() const { return rootDir_; }

  // Runs child() in a child process and waits for its status.
  int runInChild(const std::function<int()> &child);

  // Starts one child; each stage starts the next stage before running its
  // own callback. Waits for the whole chain and returns the last status.
  // Callbacks (including argument evaluation) run in child processes.
  int runPipeline(const std::vector<std::function<int()>> &stages);

  struct Redirection {
    enum Mode { INPUT, OUTPUT, APPEND } mode;
    std::string path;
  };
  // Opens and applies redirects in source order, exclusively in a child.
  // OUTPUT truncates; APPEND creates or appends. Open/setup failures return 1.
  // The caller's descriptors are never modified, including on exceptions.
  int runRedirected(const std::vector<Redirection> &redirects,
                    const std::function<int()> &child);

  struct CaptureResult {
    std::string output;
    int status;
  };
  // Drains stdout concurrently with the child, then waits for its status.
  // Captures raw bytes; trimming belongs to the evaluator. stderr and the
  // caller's descriptors are unchanged. Output is limited by string memory,
  // not pipe capacity; pipe/fork/read/allocation failures throw.
  CaptureResult capture(const std::function<int()> &child);

  // Runs child() in a child process with stdin from /dev/null, and does not
  // wait for it.
  void runInBackground(const std::function<int()> &child);

  // Collects every background child that has finished, without blocking.
  // Called before each fork; callers may poll at other quiet points too.
  void reapBackground();

  // Execs the external command words[0] with words as argv; argv borrows
  // their storage. words[0] is the name as written, which findCmd resolves
  // against rootDir. 127 if the command was not found, 126 if it could not
  // be executed.
  int runCmd(const std::vector<Value> &words);
};

#endif
