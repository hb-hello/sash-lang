#ifndef SASH_AR_H
#define SASH_AR_H

#include "Value.h"
#include "RuntimeType.h"

#include <cstddef>
#include <memory>

// One invocation's fixed-size storage, including parameters and locals.
// The caller owns this record; EvalContext only borrows its address.
struct AR {
  std::unique_ptr<Value[]> vals;
  RuntimeTypes types;

  explicit AR(std::size_t size) : vals(std::make_unique<Value[]>(size)) {}
};

#endif
