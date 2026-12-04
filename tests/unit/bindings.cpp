#include "Bindings.h"
#include "Symbol.h"

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>

struct Number { int value; };
struct Text { std::string value; };
struct Lifetime { std::shared_ptr<int> value; };

struct MoveFailure {
  MoveFailure() = default;
  MoveFailure(const MoveFailure &) = default;
  MoveFailure(MoveFailure &&) { throw std::runtime_error("move failed"); }
};

int main() {
  static_assert(!std::is_default_constructible_v<Bindings>);
  static_assert(!std::is_copy_constructible_v<Bindings>);
  static_assert(!std::is_move_constructible_v<Bindings>);
  static_assert(!std::is_destructible_v<Bindings>);

  UndoLog log;
  SymbolStore symbols;
  BindingsStore store(log);
  const Symbol *name = symbols.insert("x");
  Bindings *bindings = store.make();
  assert(bindings->insert(Number{1}));
  Number *number = bindings->get<Number>();
  assert(!bindings->insert(Number{2}) && number->value == 1);
  const Bindings &view = *bindings;
  static_assert(std::is_same_v<decltype(view.get<Number>()), const Number *>);
  assert(view.get<Number>() == number);
  assert(view.get<Text>() == nullptr);

  {
    UndoLog::Transaction transaction(log);
    assert(!bindings->insert(Number{9}));
    assert(bindings->insert(Text{"temporary"}));
    log.assign(number->value, 3);
  }
  assert(bindings->get<Number>() == number && number->value == 1);
  assert(bindings->get<Text>() == nullptr);
  {
    UndoLog::Transaction transaction(log);
    assert(bindings->insert(Text{"committed"}));
    log.assign(number->value, 4);
    transaction.commit();
  }
  assert(bindings->get<Text>()->value == "committed" && number->value == 4);

  // Ownership is recorded first, then attributes and references. Rollback
  // must restore the borrowed pointer before destroying its attributes.
  Bindings *reference = bindings;
  std::weak_ptr<int> lifetime;
  {
    UndoLog::Transaction transaction(log);
    Bindings *temporary = store.make();
    auto payload = std::make_shared<int>(7);
    lifetime = payload;
    assert(temporary->insert(Lifetime{payload}));
    payload.reset();
    log.assign(reference, temporary);
    log.record([temporary]() noexcept {
      assert(*temporary->get<Lifetime>()->value == 7);
    });
    // Grow both owning stores while undo targets are live.
    for (int i = 0; i < 1000; ++i) {
      store.make();
      symbols.insert(std::to_string(i));
    }
  }
  assert(reference == bindings && lifetime.expired());
  assert(symbols.insert("x") == name && *name == "x");
  assert(symbols.insert("999") != nullptr); // names survive rollback

  // Map rehashing must not invalidate an insertion's undo target.
  std::unordered_map<int, int> values;
  assert(log.insert(values, -1, 5));
  {
    UndoLog::Transaction transaction(log);
    for (int i = 0; i < 1000; ++i)
      assert(log.insert(values, i, i));
    assert(!log.insert(values, -1, 9));
  }
  assert(values.size() == 1 && values.at(-1) == 5);

  // A failed insertion must remove its unused record even if the exception
  // is caught inside the transaction. This later, unlogged entry must stay.
  std::unordered_map<int, MoveFailure> failures;
  {
    UndoLog::Transaction transaction(log);
    try {
      log.insert(failures, 1, MoveFailure{});
      assert(false && "move should throw");
    } catch (const std::runtime_error &) {
    }
    assert(failures.empty());
    failures.try_emplace(1);
  }
  assert(failures.size() == 1);
}
