#include "CmdFinder.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <string_view>
#include <unordered_map>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

// Command name -> file path, filled by buildCmdTable.
static std::unordered_map<std::string, std::string> cmdTable;

// Whether path names a regular file the shell may execute.
static bool isExecutable(const std::string &path) {
  struct stat info;
  return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
         faccessat(AT_FDCWD, path.c_str(), X_OK, AT_EACCESS) == 0;
}

// The first regular, executable file named name in PATH, or "" if none. An
// empty PATH entry means the working directory; an unset PATH means
// "/bin:/usr/bin", as for glibc's execvp.
static std::string searchPath(const std::string &name) {
  const char *env = std::getenv("PATH");
  const std::string_view path = env ? env : "/bin:/usr/bin";
  std::size_t begin = 0;
  while (true) {
    const std::size_t end = std::min(path.find(':', begin), path.size());
    const std::string_view dir = path.substr(begin, end - begin);
    std::string candidate = dir.empty() ? "." : std::string(dir);
    candidate += '/';
    candidate += name;
    if (isExecutable(candidate))
      return candidate;
    if (end == path.size())
      return {};
    begin = end + 1;
  }
}

void buildCmdTable(const std::vector<std::string> &names) {
  for (const auto &name : names) {
    std::string found = searchPath(name);
    if (!found.empty())
      cmdTable[name] = std::move(found);
  }
}

void workingDirChanged() {
  const char *env = std::getenv("PATH");
  const std::string_view path = env ? env : "/bin:/usr/bin";
  std::size_t begin = 0;
  while (true) {
    const std::size_t end = std::min(path.find(':', begin), path.size());
    if (end == begin || path[begin] != '/') {
      cmdTable.clear();
      return;
    }
    if (end == path.size())
      return;
    begin = end + 1;
  }
}

CmdTarget findCmd(const std::string &root, const std::string &name) {
  using Kind = CmdTarget::Kind;
  if (name.find('/') == std::string::npos) {
    // A missing entry, or a stale one whose file is gone, is searched for
    // again; only a name that PATH still does not provide fails.
    auto entry = cmdTable.find(name);
    if (entry == cmdTable.end() || !isExecutable(entry->second)) {
      buildCmdTable({name});
      entry = cmdTable.find(name);
      if (entry == cmdTable.end() || !isExecutable(entry->second))
        return {Kind::SEARCH, {}, ENOENT};
    }
    return {Kind::SEARCH, entry->second};
  }
  // Relative names, and every name under the host root, are used as given.
  if (name.front() != '/' || root.find_first_not_of('/') == std::string::npos)
    return {Kind::EXACT, name};

  // Opened per lookup rather than held, so no descriptor outlives it.
  const int rootFd = open(root.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);
  if (rootFd < 0)
    return {Kind::EXACT, {}, errno};

  // RESOLVE_IN_ROOT treats rootFd as "/" for the name and for every
  // absolute symlink met on the way to the last component. The last one is
  // not followed: exec follows it on the host, as for a rootfs whose
  // commands are links into /nix/store (bind-mounted, not inside the root).
  open_how how{};
  how.flags = O_PATH | O_NOFOLLOW | O_CLOEXEC;
  how.resolve = RESOLVE_IN_ROOT;
  const int fd = static_cast<int>(
      syscall(SYS_openat2, rootFd, name.c_str(), &how, sizeof how));
  const int openError = errno;
  close(rootFd);
  if (fd < 0)
    return {Kind::EXACT, {}, openError};

  // The descriptor's link names the file as the host sees it.
  char buffer[PATH_MAX];
  const std::string link = "/proc/self/fd/" + std::to_string(fd);
  const ssize_t length = readlink(link.c_str(), buffer, sizeof buffer);
  const int linkError = errno;
  close(fd);
  if (length < 0)
    return {Kind::EXACT, {}, linkError};
  if (static_cast<size_t>(length) == sizeof buffer)
    return {Kind::EXACT, {}, ENAMETOOLONG};
  return {Kind::EXACT, std::string(buffer, static_cast<size_t>(length))};
}
