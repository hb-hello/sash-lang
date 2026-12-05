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
 * A checker opens one Transaction for a complete input and commits only
 * after all checking succeeds. An exception leaves the guard uncommitted,
 * so its destructor rolls back. Evaluation happens after commit; external
 * effects such as commands and file writes are outside this mechanism.
 *
 * Lifetime rules:
 * - The log outlives its Transaction guard. Only one transaction may be
 *   active on a log at a time; nested transactions are not supported.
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
 *   mutations must use assign() or a component's journal-aware operation.
 */
class UndoLog {
private:
  vector<function<void()>> actions_;
  bool active_ = false;

  // Invoke and remove all actions, newest first.
  void undoAll() noexcept;

public:
  UndoLog() = default;
  UndoLog(const UndoLog &) = delete;
  UndoLog &operator=(const UndoLog &) = delete;

  bool active() const { return active_; }

  // Register an inverse BEFORE changing state. Requires an active
  // transaction. If storing the action throws, no mutation has happened.
  //
  // If the subsequent operation can fail, the inverse must also be safe
  // for that failure state. For example, an append's inverse can capture
  // the original size and pop only when the append actually succeeded.
  // Captured old values must be independent of later changes to the target.
  void record(function<void()> undo);

  // Observe the actual storage being modified, without extending its
  // lifetime. The action receives the live target at rollback, or is
  // skipped if it has expired. Other captured references must still obey
  // the ordinary lifetime contract. Requires an active transaction, just
  // like record(action); commit discards the callback without invoking it.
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
  // Outside a transaction, simply assign without recording anything.
  // The field's address must remain stable. T must be copy-constructible
  // for saving the old value, and nothrow swappable for restoration.
  // Prepare the replacement and undo record before modifying the field,
  // then use a nonthrowing swap; preparation failure leaves it unchanged.
  template <class T> void assign(T &field, type_identity_t<T> value) {
    static_assert(is_copy_constructible_v<T>);
    static_assert(is_nothrow_swappable_v<T>);
    if (active()) {
      record([&field, old = T(field)]() mutable noexcept {
        using std::swap;
        swap(field, old);
      });
    }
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
    if (!active()) {
      values.push_back(move(value));
      return;
    }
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
    if (values.find(key) != values.end())
      return false;
    if (!active())
      return values.try_emplace(move(key), move(value)).second;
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
    if (values.find(key) != values.end())
      return false;
    if (!active())
      return values.insert(move(key)).second;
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

  class Transaction {
  private:
    UndoLog &log_;
    bool finished_ = false;

  public:
    // Begin a transaction on an idle log with no pending actions. Assert
    // if a transaction is already active. The log can be reused after
    // commit or rollback.
    explicit Transaction(UndoLog &log);

    // Roll back if still open. Must not throw, including during unwinding.
    ~Transaction() noexcept;

    Transaction(const Transaction &) = delete;
    Transaction &operator=(const Transaction &) = delete;

    // Discard all records without executing them and mark the log idle.
    // Calling commit or rollback on a closed guard is a programming error.
    void commit() noexcept;

    // Undo all records in reverse order, then mark the log idle and close
    // this guard. Keep the log active until all undo actions have finished.
    void rollback() noexcept;
  };
};

#endif
