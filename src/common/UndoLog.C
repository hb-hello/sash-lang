#include "UndoLog.h"

#include <cassert>

void UndoLog::record(function<void()> undo) {
  assert(active_);
  assert(undo);
  actions_.push_back(move(undo));
}

void UndoLog::undoAll() noexcept {
  while (!actions_.empty()) {
    actions_.back()();
    actions_.pop_back();
  }
}

UndoLog::Transaction::Transaction(UndoLog &log) : log_(log) {
  assert(!log_.active_);
  assert(log_.actions_.empty());
  log_.active_ = true;
}

UndoLog::Transaction::~Transaction() noexcept {
  if (!finished_)
    rollback();
}

void UndoLog::Transaction::commit() noexcept {
  assert(!finished_);
  log_.actions_.clear();
  log_.active_ = false;
  finished_ = true;
}

void UndoLog::Transaction::rollback() noexcept {
  assert(!finished_);
  log_.undoAll();
  log_.active_ = false;
  finished_ = true;
}
