// #include "Value.h"
//
// #include <memory>
// #include <stdexcept>
// #include <utility>
//
// /*
//  * The union holds a string through a pointer, so every operation that may
//  * overwrite the active member has to release a string first, and every
//  * operation that copies one has to allocate.
//  */
//
// Value::Value(long value) : type_(INT_VALUE), integer_(value) {}
//
// Value::Value(const string &value)
//     : type_(STRING_VALUE), string_(new string(value)) {}
//
// Value::Value(bool value) : type_(BOOL_VALUE), boolean_(value) {}
//
// Value::Value(const Value &other) : type_(INT_VALUE), integer_(0) {
//   *this = other;
// }
//
// Value::Value(Value &&other) noexcept : type_(INT_VALUE), integer_(0) {
//   *this = move(other);
// }
//
// Value::~Value() {
//   if (type_ == STRING_VALUE)
//     delete string_;
// }
//
// Value &Value::operator=(const Value &other) {
//   if (this == &other)
//     return *this;
//
//   // Stage the replacement before destroying what is already here, so a
//   // throwing allocation leaves *this unchanged and nothing leaks.
//   unique_ptr<string> replacement;
//   if (other.type_ == STRING_VALUE)
//     replacement = make_unique<string>(*other.string_);
//
//   if (type_ == STRING_VALUE)
//     delete string_;
//
//   type_ = other.type_;
//   switch (type_) {
//   case INT_VALUE:
//     integer_ = other.integer_;
//     break;
//   case STRING_VALUE:
//     string_ = replacement.release();
//     break;
//   case BOOL_VALUE:
//     boolean_ = other.boolean_;
//     break;
//   }
//   return *this;
// }
//
// Value &Value::operator=(Value &&other) noexcept {
//   if (this == &other)
//     return *this;
//
//   if (type_ == STRING_VALUE)
//     delete string_;
//
//   type_ = other.type_;
//   switch (type_) {
//   case INT_VALUE:
//     integer_ = other.integer_;
//     break;
//   case STRING_VALUE:
//     string_ = other.string_;
//     break;
//   case BOOL_VALUE:
//     boolean_ = other.boolean_;
//     break;
//   }
//
//   other.type_ = INT_VALUE;
//   other.integer_ = 0;
//   return *this;
// }
//
// long Value::integer() const {
//   if (type_ != INT_VALUE)
//     throw logic_error("Value does not hold an integer");
//   return integer_;
// }
//
// const string &Value::stringValue() const {
//   if (type_ != STRING_VALUE)
//     throw logic_error("Value does not hold a string");
//   return *string_;
// }
//
// bool Value::boolean() const {
//   if (type_ != BOOL_VALUE)
//     throw logic_error("Value does not hold a Boolean");
//   return boolean_;
// }
//
// /*
//  * Printing produces the Sash literal for the value: an unadorned integer,
//  * the keywords true and false, and a string in double quotes. The stored
//  * text is the body of the literal with its quotes already stripped and its
//  * escapes left exactly as written, so re-adding the quotes round-trips the
//  * source.
//  */
// void Value::print(ostream &out) const {
//   switch (type_) {
//   case INT_VALUE:
//     out << integer_;
//     break;
//   case STRING_VALUE:
//     out << '"' << *string_ << '"';
//     break;
//   case BOOL_VALUE:
//     out << (boolean_ ? "true" : "false");
//     break;
//   }
// }
