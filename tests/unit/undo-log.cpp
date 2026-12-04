#include "UndoLog.h"

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>

// Run with:
// g++ -std=c++20 -Wall -Wextra -Werror -Isrc/common tests/unit/undo-log.cpp
//     src/common/UndoLog.C -o /tmp/undo-log-test && /tmp/undo-log-test

struct CopyFailure {
  CopyFailure() = default;
  CopyFailure(const CopyFailure &) { throw runtime_error("copy failed"); }
  friend void swap(CopyFailure &, CopyFailure &) noexcept {}
};

int main() {
  UndoLog log;
  int value = 0;
  log.assign(value, 1);
  assert(value == 1 && !log.active());

  {
    UndoLog::Transaction transaction(log);
    log.assign(value, 2);
    log.record([&value]() noexcept { assert(value == 2); });
    log.assign(value, 3);
  }
  assert(value == 1 && !log.active());

  {
    UndoLog::Transaction transaction(log);
    log.assign(value, 4);
    log.record([]() noexcept { assert(false && "committed undo ran"); });
    transaction.commit();
  }
  assert(value == 4 && !log.active());

  string name = "before";
  try {
    UndoLog::Transaction transaction(log);
    log.assign(value, 5);
    log.assign(name, "after");
    throw runtime_error("check failed");
  } catch (const runtime_error &) {
  }
  assert(value == 4 && name == "before" && !log.active());

  vector<unique_ptr<int>> owned;
  const int *reference = nullptr;
  {
    UndoLog::Transaction transaction(log);
    log.append(owned, make_unique<int>(7));
    log.assign(reference, owned.back().get());
    log.record([&reference]() noexcept { assert(*reference == 7); });
    transaction.rollback();
    assert(owned.empty() && reference == nullptr && !log.active());
  }

  // Preparing an assignment may throw before any field is changed.
  CopyFailure field;
  {
    UndoLog::Transaction transaction(log);
    log.assign(value, 6);
    try {
      log.assign(field, CopyFailure{});
      assert(false && "copy should throw");
    } catch (const runtime_error &) {
    }
    transaction.rollback();
  }
  assert(value == 4 && !log.active());

  // A failed append removes its record, so later rollback cannot pop an
  // empty vector, even if the caller catches the error and continues.
  vector<CopyFailure> failures;
  {
    UndoLog::Transaction transaction(log);
    try {
      log.append(failures, CopyFailure{});
      assert(false && "copy should throw");
    } catch (const runtime_error &) {
    }
    log.append(owned, make_unique<int>(8));
  }
  assert(failures.empty() && owned.empty() && !log.active());
  log.append(owned, make_unique<int>(9));
  {
    UndoLog::Transaction transaction(log);
    log.append(owned, make_unique<int>(10));
    transaction.commit();
  }
  assert(owned.size() == 2 && *owned[0] == 9 && *owned[1] == 10);
}
