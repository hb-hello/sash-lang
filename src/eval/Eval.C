#include "Ast.h"
#include "EvalContext.h"
#include "Value.h"

#include <stdexcept>

EvalContext &evalContext() {
  static EvalContext context;
  return context;
}

/*
 * Interpreter entry-point. The driver calls this after checkProgram
 * for each script or complete interactive input.
 */
int evaluateProgram(CompoundStmt *program) {
  UndoLog &log = undoLog();
  try {
    if (!program)
      throw std::invalid_argument("Cannot evaluate a null program");
    program->eval(evalContext());
  } catch (...) {
    log.rollback();
    throw;
  }
  log.commit();
  // TODO: Return the last exit status once EvalContext tracks execution state.
  return 0;
}

// translate Literal into Value

Value ValueExpr::eval(EvalContext &) const {
  switch (value_.type()) {
  case Literal::INT_VALUE:
    return Value::integer(value_.integer());
  case Literal::STRING_VALUE:
    return Value::string(value_.stringValue());
  case Literal::BOOL_VALUE:
    return Value::boolean(value_.boolean());
  }
  throw logic_error("ValueExpr with an unknown value tag");
}
