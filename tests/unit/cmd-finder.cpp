#include "CmdFinder.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

static void executable(const fs::path &path) {
  std::ofstream file(path);
  file << "#!/bin/sh\nexit 0\n";
  file.close();
  assert(file.good());
  assert(chmod(path.c_str(), 0755) == 0);
}

static void path(const std::string &value) {
  assert(setenv("PATH", value.c_str(), 1) == 0);
}

static void expect(const fs::path &expected) {
  const auto target = findCmd("/", "probe");
  assert(target.kind == CmdTarget::Kind::SEARCH);
  assert(target.error == 0);
  assert(fs::equivalent(target.path, expected));
}

int main() {
  char pattern[] = "/tmp/sash-finder-XXXXXX";
  const char *created = mkdtemp(pattern);
  assert(created);
  const fs::path root(created), a = root / "a", b = root / "b";
  const auto originalCwd = fs::current_path();
  const char *env = std::getenv("PATH");
  const bool hadPath = env;
  const std::string originalPath = env ? env : "";
  fs::create_directory(a);
  fs::create_directory(b);
  executable(b / "probe");
  path(a.string() + ":" + b.string());
  expect(b / "probe");
  expect(b / "probe"); // unchanged lookup uses the installed cache

  // Newly created or renamed executables in an earlier directory win.
  executable(a / "probe");
  expect(a / "probe");
  fs::rename(a / "probe", a / "other");
  expect(b / "probe");
  fs::rename(a / "other", a / "probe");
  expect(a / "probe");
  assert(chmod((a / "probe").c_str(), 0644) == 0);
  expect(b / "probe");
  assert(chmod((a / "probe").c_str(), 0755) == 0);
  expect(a / "probe");
  fs::remove(a / "probe");
  expect(b / "probe");

  // A child lookup must not drain the parent's inherited event queue.
  executable(a / "probe");
  const pid_t child = fork();
  assert(child >= 0);
  if (child == 0) {
    expect(a / "probe");
    _exit(0);
  }
  int status;
  assert(waitpid(child, &status, 0) == child);
  assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  expect(a / "probe");

  // PATH changes invalidate even if the old cached file still exists.
  path(b.string() + ":" + a.string());
  expect(b / "probe");
  path(a.string() + ":" + b.string());
  expect(a / "probe");

  // Replacing a watched directory must install watches on the replacement.
  fs::rename(a, root / "old-a");
  fs::create_directory(a);
  expect(b / "probe");
  executable(a / "probe");
  expect(a / "probe");
  fs::remove_all(a);
  expect(b / "probe");
  fs::create_directory(a);
  executable(a / "probe");
  expect(a / "probe");

  // Watch ancestors so replacing a PATH symlink is visible too.
  fs::create_directory_symlink(a, root / "link");
  path((root / "link").string() + ":" + b.string());
  fs::remove(a / "probe");
  expect(b / "probe");
  fs::remove(root / "link");
  fs::create_directory_symlink(root / "old-a", root / "link");
  expect(root / "old-a" / "probe");
  executable(a / "probe");

  // Missing PATH directories cannot hide new higher-priority commands.
  const auto missing = root / "missing";
  path(missing.string() + ":" + b.string());
  expect(b / "probe");
  fs::create_directory(missing);
  executable(missing / "probe");
  expect(missing / "probe");

  // A dangling symlink can become usable without changing its own parent.
  fs::create_directory(root / "elsewhere");
  const auto target = root / "elsewhere" / "target";
  fs::create_directory_symlink(target, root / "dangling");
  path((root / "dangling").string() + ":" + b.string());
  expect(b / "probe");
  fs::create_directory(target);
  executable(target / "probe");
  expect(target / "probe");

  // Empty and relative entries follow cd and are watched at the new cwd.
  path(":" + b.string());
  fs::current_path(a);
  workingDirChanged();
  expect(a / "probe");
  fs::current_path(b);
  workingDirChanged();
  expect(b / "probe");
  fs::current_path(root);
  path("a:" + b.string());
  workingDirChanged();
  expect(a / "probe");
  fs::remove(a / "probe");
  expect(b / "probe");
  executable(a / "probe");
  expect(a / "probe");

  // Running out of descriptors disables caching, not command lookup.
  const pid_t limited = fork();
  assert(limited >= 0);
  if (limited == 0) {
    rlimit limit{0, 0};
    assert(setrlimit(RLIMIT_NOFILE, &limit) == 0);
    path(a.string() + ":" + b.string());
    expect(a / "probe");
    assert(chmod((a / "probe").c_str(), 0644) == 0);
    expect(b / "probe");
    assert(chmod((a / "probe").c_str(), 0755) == 0);
    expect(a / "probe");
    _exit(0);
  }
  assert(waitpid(limited, &status, 0) == limited);
  assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

  // Explicit paths bypass PATH, and absent names report command-not-found.
  assert(findCmd("/", "./probe").path == "./probe");
  assert(findCmd("/", "no-such-sash-command").error == ENOENT);
  fs::current_path(originalCwd);
  if (hadPath) path(originalPath);
  else assert(unsetenv("PATH") == 0);
  workingDirChanged();
  fs::remove_all(root);
}
