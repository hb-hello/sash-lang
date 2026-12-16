#include "CmdFinder.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
std::string currentPath() {
  const char *env = std::getenv("PATH");
  return env ? env : "/bin:/usr/bin";
}

std::vector<std::string> pathDirectories(const std::string &path) {
  std::vector<std::string> dirs;
  std::size_t begin = 0;
  while (true) {
    const auto end = std::min(path.find(':', begin), path.size());
    dirs.push_back(end == begin ? "." : path.substr(begin, end - begin));
    if (end == path.size()) return dirs;
    begin = end + 1;
  }
}

class CommandCache {
  struct Watch {
    bool allEntries = false;
    std::unordered_set<std::string> children;
  };
  int fd_ = -1;
  pid_t owner_ = 0;
  std::string path_;
  bool complete_ = false;
  std::unordered_map<int, Watch> watches_;

  void watch(const std::filesystem::path &dir, const std::string &child = "") {
    constexpr auto events = IN_CREATE | IN_DELETE | IN_MOVED_FROM |
        IN_MOVED_TO | IN_ATTRIB | IN_MODIFY | IN_CLOSE_WRITE |
        IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR;
    const int wd = inotify_add_watch(fd_, dir.c_str(), events);
    if (wd < 0) {
      // Missing components are covered by the ancestor watches below, so
      // an optional ~/bin need not disable the cache. A dangling symlink
      // may gain a target elsewhere, without an event in those ancestors.
      if (errno == ENOENT || errno == ENOTDIR) {
        std::error_code error;
        if (std::filesystem::is_symlink(std::filesystem::symlink_status(dir, error)))
          complete_ = false;
      } else {
        // Permission errors and exhausted watch limits must not hide new
        // executables: use fresh searches until monitoring is available.
        complete_ = false;
      }
      return;
    }
    auto &entry = watches_[wd];
    if (child.empty()) entry.allEntries = true;
    else entry.children.insert(child);
  }

  void rebuild(const std::string &path) {
    invalidate();
    owner_ = getpid();
    path_ = path;
    fd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd_ < 0) return;
    complete_ = true;
    for (const auto &dir : pathDirectories(path)) {
      std::error_code error;
      auto name = std::filesystem::absolute(dir, error);
      if (error) {
        complete_ = false;
        continue;
      }
      watch(name);
      // Watch path components as well: replacing a directory or retargeting
      // a symlink need not send an event to the old target directory.
      // Filter these watches by child name, so unrelated ancestor changes
      // (for example other files in /tmp) do not evict the command cache.
      while (name.has_relative_path()) {
        auto parent = name.parent_path();
        watch(parent, name.filename().string());
        name = std::move(parent);
      }
    }
  }

  bool changed() {
    alignas(inotify_event) char buffer[16384];
    for (;;) {
      const auto count = read(fd_, buffer, sizeof buffer);
      if (count < 0) {
        if (errno == EINTR) continue;
        return errno != EAGAIN;
      }
      if (count == 0) return true;
      for (std::size_t offset = 0; offset < static_cast<std::size_t>(count);) {
        const auto *event = reinterpret_cast<const inotify_event *>(buffer + offset);
        // Overflow, lost watches and directory metadata changes all require
        // a fresh instance and cache. Rebuilding also discards pending events.
        if (event->mask & (IN_Q_OVERFLOW | IN_IGNORED | IN_UNMOUNT) || !event->len)
          return true;
        auto found = watches_.find(event->wd);
        if (found == watches_.end() || found->second.allEntries ||
            found->second.children.contains(event->name))
          return true;
        offset += sizeof(inotify_event) + event->len;
      }
    }
  }

public:
  std::unordered_map<std::string, std::string> commands;
  ~CommandCache() { if (fd_ >= 0) close(fd_); }

  void invalidate() {
    commands.clear();
    watches_.clear();
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    complete_ = false;
  }

  void refresh() {
    const auto path = currentPath();
    // fork shares the inotify queue. Give each interpreter child its own
    // instance before reading, so it cannot consume the parent's events.
    if (owner_ != getpid() || path_ != path || !complete_ || changed())
      rebuild(path);
  }
};

CommandCache &commandCache() {
  static CommandCache cache;
  return cache;
}
} // namespace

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
  auto &cache = commandCache();
  cache.refresh();
  for (const auto &name : names) {
    std::string found = searchPath(name);
    if (!found.empty())
      cache.commands[name] = std::move(found);
    else
      cache.commands.erase(name);
  }
}

void workingDirChanged() {
  for (const auto &dir : pathDirectories(currentPath())) {
    if (dir.front() != '/') {
      commandCache().invalidate();
      return;
    }
  }
}

CmdTarget findCmd(const std::string &root, const std::string &name) {
  using Kind = CmdTarget::Kind;
  if (name.find('/') == std::string::npos) {
    auto &cache = commandCache();
    cache.refresh();
    auto entry = cache.commands.find(name);
    if (entry == cache.commands.end() || !isExecutable(entry->second)) {
      std::string found = searchPath(name);
      if (found.empty()) {
        cache.commands.erase(name);
        return {Kind::SEARCH, {}, ENOENT};
      }
      entry = cache.commands.insert_or_assign(name, std::move(found)).first;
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
