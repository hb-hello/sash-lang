#include "CmdRunner.h"

#include "CmdFinder.h"
#include "ValueOps.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <cstring>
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

  const pid_t pid = fork();
  if (pid < 0)
    throw std::system_error(errno, std::generic_category(), "fork");

  if (pid == 0) {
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
