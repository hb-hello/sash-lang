#include "Value.h"

#include <cassert>
#include <iomanip>
#include <sstream>
#include <unordered_map>

static std::string printed(const Value &v) {
  std::ostringstream out;
  v.print(out);
  return out.str();
}

int main() {
  static_assert(sizeof(Value) == 8);
  assert(printed(Value{}) == "0");
  assert(printed(Value::integer(-42)) == "-42");
  assert(printed(Value::boolean(true)) == "true");
  assert(printed(Value::boolean(false)) == "false");
  assert(printed(Value::string("a\"b\\c\n\r\t")) == "\"a\\\"b\\\\c\\n\\r\\t\"");
  assert(printed(Value::list({})) == "[]");
  assert(printed(Value::dict({})) == "{}");
  assert(printed(Value::string("")) == "\"\"");
  const auto limit = std::int64_t{1} << 60;
  assert(printed(Value::integer(-limit)) == std::to_string(-limit));
  assert(printed(Value::integer(limit - 1)) == std::to_string(limit - 1));
  for (auto number : {-limit - 1, limit}) {
    try { Value::integer(number); assert(false); }
    catch (const std::out_of_range &) {}
  }

  auto nested = Value::list({Value::integer(1), Value::boolean(false),
      Value::pair(Value::string("x"), Value::list({Value::integer(-2)})),
      Value::dict({{Value::string("key"), Value::boolean(true)}})});
  assert(printed(nested) == "[1, false, (\"x\", [-2]), {\"key\": true}]");
  std::ostringstream formatted;
  formatted << std::hex << std::boolalpha;
  Value::list({Value::integer(26), Value::boolean(false)}).print(formatted);
  assert(formatted.str() == "[26, false]");

  // A copy keeps all nested data alive after the source is overwritten.
  Value copied = nested;
  nested = Value::integer(0);
  assert(printed(copied) == "[1, false, (\"x\", [-2]), {\"key\": true}]");
  Value moved = std::move(copied);
  assert(printed(copied) == "0");
  Value &alias = moved;
  moved = alias;
  moved = std::move(alias);
  copied = std::move(moved);
  assert(printed(moved) == "0");
  assert(printed(copied).starts_with("[1, false"));

  const auto text = Value::string("same");
  const auto otherText = Value::string("same");
  assert(text.payload() != otherText.payload());
  assert(text == otherText && text.hash() == otherText.hash());
  assert(Value::integer(1) != Value::boolean(true));
  assert(Value::list({text}) != Value::pair(text, text));

  // Dictionaries compare/hash by entries, including nested keys/values,
  // regardless of allocation identity, insertion order, or bucket order.
  const auto first = Value::dict({
      {Value::string("a"), Value::list({Value::integer(1), text})},
      {Value::pair(Value::integer(2), Value::boolean(true)), Value::string("b")}});
  const auto second = Value::dict({
      {Value::pair(Value::integer(2), Value::boolean(true)), Value::string("b")},
      {Value::string("a"), Value::list({Value::integer(1), otherText})}});
  assert(first == second && first.hash() == second.hash());
  assert(Value::list({first}) == Value::list({second}));
  assert(Value::list({first}).hash() == Value::list({second}).hash());
  std::unordered_map<Value, Value, ValueHash> map;
  map.emplace(first, text);
  assert(map.at(second) == otherText);
  auto duplicates = Value::dict({{text, Value::integer(1)},
                                 {otherText, Value::integer(2)}});
  assert(printed(duplicates) == "{\"same\": 2}");
  auto changed = Value::dict({{Value::string("a"), Value::integer(99)}});
  assert(first != changed);
  assert(Value::list({text, changed}) != Value::list({changed, text}));
}
