#ifndef SASH_CMD_FINDER_H
#define SASH_CMD_FINDER_H

#include <string>

/*
 * Decides how an external command is executed:
 *
 *   name without '/'   SEARCH  execvp(name): the OS searches PATH
 *   name starting '/'  EXACT   execv(name resolved inside root)
 *   other name with /  EXACT   execv(name), relative to the working directory
 *
 * The root (SASH_CMD_ROOT_DIR) applies only to absolute names, never to the
 * PATH search. With the host root "/" the name is used unchanged and nothing
 * is touched. Otherwise the directories of the name are looked up as if
 * root were "/" (openat2 RESOLVE_IN_ROOT), so absolute symlinks inside root,
 * such as bin -> /usr/bin, stay inside it; path is the resulting host path
 * of the last component. That component is not followed here: exec follows
 * it on the host, so a command linking into /nix/store works, but one
 * linking to another absolute path inside root would not. Only this lookup
 * is rerooted: shebangs and the ELF loader still resolve on the host.
 *
 * Whether the file may be executed is left to exec. A lookup that fails sets
 * error to its errno, and path is then empty.
 */
struct CmdTarget {
  enum class Kind { SEARCH, EXACT };
  Kind kind;
  std::string path;
  int error = 0;
};

CmdTarget findCmd(const std::string &root, const std::string &name);

#endif
