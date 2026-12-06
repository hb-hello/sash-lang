#ifndef SASH_UNDO_LOG_H
#define SASH_UNDO_LOG_H

#include <functional>
#include <memory>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace std;

/*
 * One chronological journal shared by every component participating in a
 * transaction. Knows nothing about types, symbols, scopes, or AST nodes.
 *
 * Each successful mutation has an undo action. Rollback invokes actions
 * in reverse order and removes them :
 *
 *   append a new Type          -> pop it from its owning vector
 *   bind an old VAR to it      -> restore the old binding
 *   insert a symbol using it   -> erase that table entry
 *
 * Reversing these actions removes references before destroying the Type.
 * An insertion into a table with both a map and an order vector must undo
 * both structures. Log allocation ownership before publishing references.
 *
 * One transaction is always open. commit() discards its actions; rollback()
 * executes them in reverse. Both leave a fresh empty journal. There are no
 * nested transactions or automatic scope-exit rollbacks. Destruction discards
 * pending actions without executing them: targets may already be destroyed.
 * Callers explicitly finish work at phase boundaries, after local guards
 * unwind and before undo targets disappear. External effects are not undone.
 *
 * Lifetime rules:
 * - Undo targets must remain alive, at stable addresses, until their undo
 *   actions execute or are discarded. Capturing references to elements of
 *   a growing vector is unsafe; heap objects owned by unique_ptrs are stable.
 * - For targets that may disappear early, record(weakTarget, action) skips
 *   restoration after destruction. Use it only when destroying the target
 *   already makes that undo unnecessary. Ordinary record, assign, insert,
 *   and append retain the stable-lifetime requirement above.
 * - Undo actions must not throw, append records, or start transactions.
 *   Restoration should not allocate. Rollback during exception unwinding
 *   must be safe; a throwing undo action is a programming error.
 * - The journal does not intercept ordinary assignments. All persistent
 *   mutations must be covered by an undo action: either an individual
 *   operation or a snapshot registered before a whole phase (evaluation).
 */
class UndoLog {
private:
  vector<function<void()>> actions_;
  bool settling_ = false;

  // Reentrant recording/commit/rollback during settlement is a programming
  // error, rejected even in release builds. Single-threaded use only.
  void requireReady() const noexcept;

public:
  UndoLog() = default;
  UndoLog(const UndoLog &) = delete;
  UndoLog &operator=(const UndoLog &) = delete;

  bool empty() const noexcept { return actions_.empty(); }

  // Call only at a boundary, with no journaled mutation in progress.
  void commit() noexcept;
  void rollback() noexcept;

  // Register an inverse BEFORE changing state. No commit or rollback may
  // be in progress. If storing the action throws, no mutation has happened.
  //
  // If the subsequent operation can fail, the inverse must also be safe
  // for that failure state. For example, an append's inverse can capture
  // the original size and pop only when the append actually succeeded.
  // Captured old values must be independent of later changes to the target.
  void record(function<void()> undo);

  // Observe the actual storage being modified, without extending its
  // lifetime. The action receives the live target at rollback, or is
  // skipped if it has expired. Other captured references must still obey
  // the ordinary lifetime contract. Commit discards the callback without
  // invoking it.
  template <class T, class Action>
  void record(weak_ptr<T> target, Action action) {
    static_assert(is_nothrow_invocable_v<Action &, T &>,
                  "Undo actions must not throw");
    record([target = move(target), action = move(action)]() mutable noexcept {
      if (auto alive = target.lock())
        action(*alive);
    });
  }

  // Save the field's old value, register its inverse, then replace it.
  // The field's address must remain stable. T must be copy-constructible
  // for saving the old value, and nothrow swappable for restoration.
  // Prepare the replacement and undo record before modifying the field,
  // then use a nonthrowing swap; preparation failure leaves it unchanged.
  template <class T> void assign(T &field, type_identity_t<T> value) {
    static_assert(is_copy_constructible_v<T>);
    static_assert(is_nothrow_swappable_v<T>);
    requireReady();
    record([&field, old = T(field)]() mutable noexcept {
      using std::swap;
      swap(field, old);
    });
    using std::swap;
    swap(field, value);
  }

  // Append a value, including move-only owners such as unique_ptr. Rollback
  // removes it after undoing later actions; commit keeps it. The vector
  // itself must stay at a stable address, and other size changes must also
  // be journaled. Capacity growth is not undone. A failed append leaves the
  // vector unchanged and removes its unused undo record.
  template <class T> void append(vector<T> &values, type_identity_t<T> value) {
    static_assert(is_nothrow_move_constructible_v<T> || is_copy_constructible_v<T>);
    static_assert(is_nothrow_destructible_v<T>);
    record([&values]() noexcept { values.pop_back(); });
    try {
      values.push_back(move(value));
    } catch (...) {
      actions_.pop_back();
      throw;
    }
  }

  // Insert without replacing an existing key. Rollback erases only entries
  // inserted by this transaction. The map must stay alive at a stable
  // address; its hash, equality, and element destructors must not throw
  // during erase. Rehashing is safe: undo captures a key, not an iterator.
  // A failed insertion removes its unused undo record.
  template <class Key, class Value, class Hash, class Equal, class Alloc>
  bool insert(unordered_map<Key, Value, Hash, Equal, Alloc> &values,
              type_identity_t<Key> key, type_identity_t<Value> value) {
    requireReady();
    if (values.find(key) != values.end())
      return false;
    record([&values, key]() noexcept { values.erase(key); });
    try {
      bool inserted = values.try_emplace(move(key), move(value)).second;
      if (!inserted)
        actions_.pop_back();
      return inserted;
    } catch (...) {
      actions_.pop_back();
      throw;
    }
  }

  // The set counterpart of the map insert above, with the same rules:
  // false for a key already present, and rollback erases only keys this
  // transaction inserted.
  template <class Key, class Hash, class Equal, class Alloc>
  bool insert(unordered_set<Key, Hash, Equal, Alloc> &values,
              type_identity_t<Key> key) {
    requireReady();
    if (values.find(key) != values.end())
      return false;
    record([&values, key]() noexcept { values.erase(key); });
    try {
      bool inserted = values.insert(move(key)).second;
      if (!inserted)
        actions_.pop_back();
      return inserted;
    } catch (...) {
      actions_.pop_back();
      throw;
    }
  }
};

// Shared journal for the process's checking and evaluation entry points.
// Local logs remain available for isolated contexts and tests.
UndoLog &undoLog();

#endif
