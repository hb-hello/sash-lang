#ifndef SASH_CMD_FINDER_H
#define SASH_CMD_FINDER_H

#include <string>
#include <vector>

/*
 * Decides how an external command is executed:
 *
 *   name without '/'   SEARCH  execvp(path), path from cmdTable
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
 * A name without '/' is looked up in cmdTable, a cache of command name ->
 * file path. Nonblocking inotify watches invalidate it when PATH directories
 * change. PATH changes and cd with relative entries rebuild the watches;
 * forked interpreters use independent event queues. If watches cannot be
 * installed, lookups fall back to fresh PATH searches. On a miss, or when
 * the cached file is no longer a regular executable, PATH is searched; only
 * a name still missing then fails with ENOENT. path then contains
 * '/', so execvp does not search again but keeps its /bin/sh fallback for a
 * script without a shebang.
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

// Searches PATH for each name and records the first regular, executable
// file found, adding or replacing its entry. A name not found is removed.
void buildCmdTable(const std::vector<std::string> &names);

// Called after the working directory changes. Clears cmdTable when PATH has
// a relative entry (empty, or not starting with '/'), since those entries
// now name other directories. Watches are rebuilt on the next lookup.
void workingDirChanged();

#endif
