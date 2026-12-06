#include "UndoLog.h"

#include <exception>

void UndoLog::requireReady() const noexcept {
  if (settling_)
    std::terminate();
}

void UndoLog::record(function<void()> undo) {
  requireReady();
  if (!undo)
    std::terminate();
  actions_.push_back(move(undo));
}

void UndoLog::commit() noexcept {
  requireReady();
  settling_ = true;
  actions_.clear();
  settling_ = false;
}

void UndoLog::rollback() noexcept {
  requireReady();
  settling_ = true;
  while (!actions_.empty()) {
    actions_.back()();
    actions_.pop_back();
  }
  settling_ = false;
}

UndoLog &undoLog() {
  static UndoLog log;
  return log;
}
