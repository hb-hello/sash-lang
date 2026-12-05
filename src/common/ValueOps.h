#ifndef VALUE_OPS_H
#define VALUE_OPS_H

#include "Value.h"

// Runtime operations on Values. Implementations belong in ValueOps.C;
// tag dispatch, Mem and storage types remain implementation details.

// Index strings, lists, dictionaries or tuples. Inputs are borrowed; the
// result owns its reference and releases it automatically on destruction.
// Unsupported tags (such as int/bool) throw std::logic_error rather than
// providing a default implementation. Invalid keys/indices are also errors.
Value get(const Value &container, const Value &key);

// container is an owning slot; key and replacement are borrowed. Detach a
// shared allocation before writing, replacing container's encoded pointer
// and releasing its old reference. Acquire replacement ownership before
// releasing the old element, since inputs may alias existing elements.
// Unsupported tags throw std::logic_error. Invalid keys/indices are errors;
// dictionaries may insert an absent key. Failures leave container unchanged.
void update(Value &container, const Value &key, const Value &replacement);

#endif
