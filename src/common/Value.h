#ifndef VALUE_H
#define VALUE_H

#include <ostream>
#include <string>

using namespace std;

/*
 * Value uses a tag to identify the active member of a union. The string is
 * stored through a pointer because string itself requires construction and
 * destruction. Implement the copy and move operations, destructor, accessors,
 * and print in Value.C so callers never manage the union directly.
 */
class Value {
 public:
   enum ValueType { INT_VALUE, STRING_VALUE, BOOL_VALUE };

 private:
   ValueType type_;
   union {
      long integer_;
      string *string_;
      bool boolean_;
   };

 public:
   explicit Value(long value);
   explicit Value(const string &value);
   explicit Value(bool value);
   Value(const Value &other);
   Value(Value &&other) noexcept;
   ~Value();

   Value &operator=(const Value &other);
   Value &operator=(Value &&other) noexcept;

   ValueType type() const { return type_; }
   long integer() const;
   const string &stringValue() const;
   bool boolean() const;

   void print(ostream &out) const;
};

inline ostream &operator<<(ostream &out, const Value &value)
{
   value.print(out);
   return out;
}

#endif
