#include "UndoLog.h"

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>

// Run with: make test-unit

struct CopyFailure {
  CopyFailure() = default;
  CopyFailure(const CopyFailure &) { throw runtime_error("copy failed"); }
  friend void swap(CopyFailure &, CopyFailure &) noexcept {}
};

int main() {
  UndoLog log;
  int value = 0;
  log.assign(value, 1);
  assert(value == 1 && !log.empty());
  log.commit();

  {
    log.assign(value, 2);
    log.record([&value]() noexcept { assert(value == 2); });
    log.assign(value, 3);
    log.rollback();
  }
  assert(value == 1 && log.empty());

  {
    log.assign(value, 4);
    log.record([]() noexcept { assert(false && "committed undo ran"); });
    log.commit();
  }
  assert(value == 4 && log.empty());

  string name = "before";
  try {
    log.assign(value, 5);
    log.assign(name, "after");
    throw runtime_error("check failed");
  } catch (const runtime_error &) {
    log.rollback();
  }
  assert(value == 4 && name == "before" && log.empty());

  vector<unique_ptr<int>> owned;
  const int *reference = nullptr;
  {
    log.append(owned, make_unique<int>(7));
    log.assign(reference, owned.back().get());
    log.record([&reference]() noexcept { assert(*reference == 7); });
    log.rollback();
    assert(owned.empty() && reference == nullptr && log.empty());
  }

  // Preparing an assignment may throw before any field is changed.
  CopyFailure field;
  {
    log.assign(value, 6);
    try {
      log.assign(field, CopyFailure{});
      assert(false && "copy should throw");
    } catch (const runtime_error &) {
    }
    log.rollback();
  }
  assert(value == 4 && log.empty());

  // A failed append removes its record, so later rollback cannot pop an
  // empty vector, even if the caller catches the error and continues.
  vector<CopyFailure> failures;
  {
    try {
      log.append(failures, CopyFailure{});
      assert(false && "copy should throw");
    } catch (const runtime_error &) {
    }
    log.append(owned, make_unique<int>(8));
    log.rollback();
  }
  assert(failures.empty() && owned.empty() && log.empty());
  log.append(owned, make_unique<int>(9));
  log.commit();
  {
    log.append(owned, make_unique<int>(10));
    log.commit();
  }
  assert(owned.size() == 2 && *owned[0] == 9 && *owned[1] == 10);

  // Observed actions keep the same reverse ordering as ordinary actions.
  auto target = make_shared<int>(0);
  {
    log.record(weak_ptr{target}, [](int &field) noexcept {
      assert(field == 1);
      field = 0;
    });
    *target = 1;
    log.record(weak_ptr{target}, [](int &field) noexcept {
      assert(field == 2);
      field = 1;
    });
    *target = 2;
    log.rollback();
  }
  assert(*target == 0);

  // An undo callback must not keep its observed target alive.
  weak_ptr<int> observer = target;
  {
    log.record(observer, [](int &) noexcept {
      assert(false && "expired target action ran");
    });
    target.reset();
    assert(observer.expired());
    log.rollback();
  }

  target = make_shared<int>(7);
  {
    log.record(weak_ptr{target}, [](int &) noexcept {
      assert(false && "committed observed action ran");
    });
    log.commit();
  }
  assert(*target == 7);

  // Set insertion: rollback erases only what the transaction inserted.
  unordered_set<int> set{1};
  {
    assert(!log.insert(set, 1));
    assert(log.insert(set, 2));
    assert(set.size() == 2);
    log.rollback();
  }
  assert(set.size() == 1 && set.count(1));
  {
    assert(log.insert(set, 3));
    log.commit();
  }
  assert(set.size() == 2 && set.count(3));
  log.commit();

  // Separate phase functions contribute to one journal. Failure after local
  // guards unwind restores both phases; commit establishes the next baseline.
  int checked = 0, evaluated = 0;
  bool inPhase = false;
  struct Guard {
    bool &active;
    explicit Guard(bool &flag) : active(flag) { active = true; }
    ~Guard() { active = false; }
  };
  auto check = [&] { log.assign(checked, checked + 1); };
  auto eval = [&](bool fail) {
    Guard guard(inPhase);
    log.assign(evaluated, evaluated + 1);
    log.record([&]() noexcept { assert(!inPhase); });
    if (fail)
      throw runtime_error("evaluation failed");
  };
  check();
  try {
    eval(true);
  } catch (const runtime_error &) {
    log.rollback();
  }
  assert(checked == 0 && evaluated == 0 && log.empty());
  check();
  eval(false);
  log.commit();
  check();
  log.rollback();
  assert(checked == 1 && evaluated == 1 && log.empty());

  // Empty boundaries are harmless, and scope exit does not run undo actions.
  log.rollback();
  log.commit();
  {
    UndoLog temporary;
    temporary.assign(value, 99);
  }
  assert(value == 99);
}
