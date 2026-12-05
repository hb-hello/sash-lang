#ifndef LITERAL_H
#define LITERAL_H

#include <ostream>
#include <string>

using namespace std;

/*
 * Literal uses a tag to identify the active member of a union. The string is
 * stored through a pointer because string itself requires construction and
 * destruction. The copy and move operations, destructor, accessors,
 * and print live in Literal.C so callers never manage the union directly.
 */
class Literal {
public:
  enum LiteralType { INT_VALUE, STRING_VALUE, BOOL_VALUE };

private:
  LiteralType type_;
  union {
    long integer_;
    string *string_;
    bool boolean_;
  };

public:
  explicit Literal(long value);
  explicit Literal(const string &value);
  explicit Literal(bool value);
  Literal(const Literal &other);
  Literal(Literal &&other) noexcept;
  ~Literal();

  Literal &operator=(const Literal &other);
  Literal &operator=(Literal &&other) noexcept;

  LiteralType type() const { return type_; }
  long integer() const;
  const string &stringValue() const;
  bool boolean() const;

  void print(ostream &out) const;
};

inline ostream &operator<<(ostream &out, const Literal &value) {
  value.print(out);
  return out;
}

#endif
