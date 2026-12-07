#include "CmdRunner.h"

#include "CmdFinder.h"
#include "ValueOps.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <cstring>
#include <exception>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

CmdRunner::CmdRunner(std::string rootDir) : rootDir_(std::move(rootDir)) {
  struct stat info;
  const int error = stat(rootDir_.c_str(), &info) < 0 ? errno
                    : S_ISDIR(info.st_mode)           ? 0
                                                      : ENOTDIR;
  if (error)
    throw std::system_error(error, std::generic_category(),
                            "command root directory '" + rootDir_ + "'");
}

pid_t CmdRunner::startChild(const std::function<int()> &child) {
  reapBackground();

  // Unflushed output would otherwise be copied into the child and written
  // twice.
  std::cout.flush();
  std::cerr.flush();
  std::fflush(nullptr);

  // Do not let a child run the interpreter's handler before resetting it.
  sigset_t blocked, previous;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGINT);
  if (sigprocmask(SIG_BLOCK, &blocked, &previous) < 0)
    throw std::system_error(errno, std::generic_category(), "sigprocmask");
  const pid_t pid = fork();
  const int forkError = errno;
  if (pid != 0) {
    sigprocmask(SIG_SETMASK, &previous, nullptr);
    if (pid < 0)
      throw std::system_error(forkError, std::generic_category(), "fork");
  }

  if (pid == 0) {
    struct sigaction action{};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, nullptr) < 0)
      _exit(1);
    sigprocmask(SIG_SETMASK, &previous, nullptr);
    // The parent's background children are not this process's to collect.
    background_.clear();
    int status = 1;
    try {
      status = child();
    } catch (const std::exception &problem) {
      std::cerr << problem.what() << '\n';
    } catch (...) {
      std::cerr << "unexpected exception in a child process\n";
    }
    // Leave with _exit: exit would run the parent's static destructors
    // (contexts, undo log) and atexit handlers in this copy of the process.
    // _exit does not flush either, so the child's own output is flushed here.
    std::cout.flush();
    std::cerr.flush();
    std::fflush(nullptr);
    _exit(status & 0xff);
  }
  return pid;
}

int CmdRunner::waitChild(pid_t pid) {
  int status = 0;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      throw std::system_error(errno, std::generic_category(), "waitpid");

  if (WIFEXITED(status))
    return WEXITSTATUS(status);
  if (WIFSIGNALED(status))
    return 128 + WTERMSIG(status);
  return 1; // not reached: waitpid without WUNTRACED reports only the above
}

int CmdRunner::runInChild(const std::function<int()> &child) {
  return waitChild(startChild(child));
}

int CmdRunner::runRedirected(const std::vector<Redirection> &redirects,
                             const std::function<int()> &child) {
  return runInChild([&]() {
    for (const auto &redirect : redirects) {
      const bool input = redirect.mode == Redirection::INPUT;
      const int target = input ? STDIN_FILENO : STDOUT_FILENO;
      const int flags = input ? O_RDONLY : O_WRONLY | O_CREAT |
          (redirect.mode == Redirection::APPEND ? O_APPEND : O_TRUNC);
      const int fd = open(redirect.path.c_str(), flags | O_CLOEXEC, 0666);
      if (fd < 0)
        throw std::system_error(errno, std::generic_category(), redirect.path);
      // If a standard descriptor was closed, open may return it directly.
      // In that case dup2 would not clear CLOEXEC, so clear it explicitly.
      const int result = fd == target ? fcntl(fd, F_SETFD, 0)
                                      : dup2(fd, target);
      const int error = errno;
      if (fd != target)
        close(fd);
      if (result < 0)
        throw std::system_error(error, std::generic_category(), redirect.path);
    }
    return child();
  });
}

CmdRunner::CaptureResult CmdRunner::capture(const std::function<int()> &child) {
  int ends[2];
  if (pipe(ends) < 0)
    throw std::system_error(errno, std::generic_category(), "pipe");
  pid_t pid;
  try {
    pid = startChild([&]() {
      close(ends[0]);
      if (dup2(ends[1], STDOUT_FILENO) < 0)
        throw std::system_error(errno, std::generic_category(), "dup2");
      if (ends[1] != STDOUT_FILENO)
        close(ends[1]);
      return child();
    });
  } catch (...) {
    close(ends[0]);
    close(ends[1]);
    throw;
  }
  close(ends[1]);

  std::string output;
  std::exception_ptr failure;
  try {
    char buffer[8192];
    for (;;) {
      const ssize_t count = read(ends[0], buffer, sizeof(buffer));
      if (count == 0)
        break;
      if (count < 0) {
        if (errno == EINTR)
          continue;
        throw std::system_error(errno, std::generic_category(), "read capture");
      }
      output.append(buffer, static_cast<size_t>(count));
    }
  } catch (...) {
    failure = std::current_exception();
  }
  // Close before waiting even on read/allocation failure, so a writer
  // cannot remain blocked on a full pipe that nobody is draining.
  close(ends[0]);
  const int status = waitChild(pid);
  if (failure)
    std::rethrow_exception(failure);
  return {std::move(output), status};
}

int CmdRunner::runPipeline(const std::vector<std::function<int()>> &stages) {
  if (stages.empty())
    throw std::logic_error("Empty pipeline");
  return runInChild([&]() { return runPipelineStage(stages, 0); });
}

int CmdRunner::runPipelineStage(
    const std::vector<std::function<int()>> &stages, size_t index) {
  if (index + 1 == stages.size())
    return stages[index]();

  int ends[2];
  if (pipe(ends) < 0)
    throw std::system_error(errno, std::generic_category(), "pipe");

  pid_t next;
  try {
    next = startChild([&]() {
      close(ends[1]);
      if (dup2(ends[0], STDIN_FILENO) < 0) {
        const int error = errno;
        close(ends[0]);
        throw std::system_error(error, std::generic_category(), "dup2");
      }
      if (ends[0] != STDIN_FILENO)
        close(ends[0]);
      return runPipelineStage(stages, index + 1);
    });
  } catch (...) {
    close(ends[0]);
    close(ends[1]);
    throw;
  }
  close(ends[0]);

  // Even when setup or evaluation fails, release the pipe and collect the
  // downstream child. A wrapper must not keep a writer or reader alive
  // while waiting: downstream needs EOF, and upstream may need SIGPIPE.
  std::exception_ptr failure;
  try {
    if (dup2(ends[1], STDOUT_FILENO) < 0)
      throw std::system_error(errno, std::generic_category(), "dup2");
    if (ends[1] != STDOUT_FILENO)
      close(ends[1]);
    ends[1] = -1;
    stages[index]();
  } catch (...) {
    failure = std::current_exception();
  }
  std::cout.flush();
  std::fflush(stdout);
  if (ends[1] >= 0)
    close(ends[1]);
  close(STDOUT_FILENO);
  close(STDIN_FILENO);
  const int status = waitChild(next);
  if (failure)
    std::rethrow_exception(failure);
  return status;
}

void CmdRunner::runInBackground(const std::function<int()> &child) {
  background_.push_back(startChild([&child]() {
    // Without job control a background command must not read the terminal
    // the shell is reading from.
    const int null = open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (null >= 0) {
      dup2(null, STDIN_FILENO); // the duplicate does not inherit O_CLOEXEC
      close(null);
    }
    return child();
  }));
}

void CmdRunner::reapBackground() {
  std::erase_if(background_, [](pid_t pid) {
    int status;
    const pid_t done = waitpid(pid, &status, WNOHANG);
    // Keep a child that is still running (0) or a poll that was interrupted.
    return done == pid || (done < 0 && errno != EINTR);
  });
}

int CmdRunner::runCmd(const std::vector<Value> &words) {
  if (words.empty())
    throw std::logic_error("External command has no name");
  const std::string &name = value_ops::asString(words[0]);
  const CmdTarget target = findCmd(rootDir_, name);

  // Reports a failed lookup or exec the way shells do and returns the
  // status: 127 if nothing was found, 126 if it could not be executed.
  auto fail = [&name, &target](int error) {
    const bool notFound =
        error == ENOENT && target.kind == CmdTarget::Kind::SEARCH;
    const std::string message =
        name + ": " + (notFound ? "command not found" : std::strerror(error)) +
        "\n";
    [[maybe_unused]] auto written =
        write(STDERR_FILENO, message.data(), message.size());
    return error == ENOENT ? 127 : 126;
  };
  if (target.error)
    return fail(target.error);

  // Everything the child needs is built here: between fork and exec it
  // allocates nothing on the success path. argv borrows each word's
  // storage, which words keeps alive (and fork copies for the child).
  std::vector<char *> argv;
  argv.reserve(words.size() + 1);
  for (const auto &word : words)
    argv.push_back(const_cast<char *>(value_ops::asString(word).c_str()));
  argv.push_back(nullptr); // exec never writes through argv

  return runInChild([&]() {
    if (target.kind == CmdTarget::Kind::SEARCH)
      execvp(target.path.c_str(), argv.data());
    else
      execv(target.path.c_str(), argv.data());
    return fail(errno); // exec returned, so it failed
  });
}
