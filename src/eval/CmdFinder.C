#include "CmdFinder.h"

#include <cerrno>
#include <climits>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <unistd.h>

CmdTarget findCmd(const std::string &root, const std::string &name) {
  using Kind = CmdTarget::Kind;
  if (name.find('/') == std::string::npos)
    return {Kind::SEARCH, name};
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
