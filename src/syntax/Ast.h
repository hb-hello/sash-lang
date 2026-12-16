#ifndef AST_H
#define AST_H

#include "Literal.h"
#include "ProgramElem.h"
#include "Value.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace std;

/*
 * Sash AST class design
 *
 * ProgramElem holds a source location. AstNode is the common base for three
 * sibling hierarchies: ExprNode, StmtNode, and CmdNode. Concrete classes end
 * in Expr, Stmt, or Cmd, except for the small supporting class Param.
 *
 * The virtual operations let a later compiler phase work through a pointer
 * to a base class. For example, an interpreter can evaluate an ExprNode
 * without first testing whether it is a VarExpr, OpExpr, or another concrete
 * class. A whole program, like each statement body, is a CompoundStmt.
 *
 * Each parent owns its children. Constructors accept raw child pointers for
 * convenient use in Bison actions, then take ownership immediately. Do not
 * delete or reuse a child pointer after passing it to a constructor. The
 * unique_ptr members release children when the AST is destroyed.
 *
 * Assignment 3 adds list, dictionary, and pair literals to the Assignment 2
 * tree. Add parsing and print implementations for these nodes, and implement
 * the declared check operations. The supplied declarations express the
 * AST shape; Type and CheckContext are designed and implemented by you.
 * eval remains a placeholder for a later assignment.
 */

class Bindings;
class CmdNode;
class CompoundStmt;
class EvalContext;
class ExprNode;
class StmtNode;
class Type;
class CheckContext;

// The three abstract categories share location and printing via AstNode.
class AstNode : public ProgramElem {
public:
  explicit AstNode(const SrcLoc &loc) : ProgramElem(loc) {}
};

class ExprNode : public AstNode {
public:
  explicit ExprNode(const SrcLoc &loc) : AstNode(loc) {}
  // Checking an expression derives its type.
  virtual const Type *check(CheckContext &) {
    throw logic_error("checking is not implemented");
  }
  virtual Value eval(EvalContext &) const {
    throw logic_error("evaluation is not implemented");
  }
  virtual void printCond(ostream &out, int indent = 0) const;

  // A command argument or redirection target written in parentheses,
  // `echo (x)`, is an expression; written bare, `echo x`, it is a word.
  // The parser marks the parenthesized ones.
  void setParenthesized() { parenthesized_ = true; }
  bool parenthesized() const { return parenthesized_; }

private:
  bool parenthesized_ = false;
};

// Synthesized result for the missing-return check. Loops conservatively
// fall through; this is not a complete model of break/continue or divergence.
enum class Flow { FallsThrough, Returns };

class StmtNode : public AstNode {
public:
  explicit StmtNode(const SrcLoc &loc) : AstNode(loc) {}
  // A statement is checked for validity and evaluated for its effects.
  virtual Flow check(CheckContext &) {
    throw logic_error("checking is not implemented");
  }
  virtual void eval(EvalContext &) const {
    throw logic_error("evaluation is not implemented");
  }
};

class CmdNode : public AstNode {
public:
  explicit CmdNode(const SrcLoc &loc) : AstNode(loc) {}
  // A command checks embedded expressions and evaluates to exit status.
  virtual void check(CheckContext &) {
    throw logic_error("checking is not implemented");
  }
  virtual int eval(EvalContext &) const {
    throw logic_error("evaluation is not implemented");
  }
};

class ValueExpr : public ExprNode {
private:
  Literal value_;

public:
  ValueExpr(Literal value, const SrcLoc &loc)
      : ExprNode(loc), value_(move(value)) {}

  const Literal &value() const { return value_; }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

// A node that needs attributes bound to it during checking or evaluation
class Bound {
private:
  // Borrowed from the CheckContext's BindingsStore;
  Bindings *bindings_ = nullptr;

public:
  Bindings *bindings() const { return bindings_; }
  // Journaled, so a failed input leaves its nodes without dangling
  // pointers.
  void bind(CheckContext &, Bindings *bindings);
};

class VarExpr : public ExprNode, public Bound {
private:
  string name_;
  const Type *callType_ = nullptr;

public:
  VarExpr(string name, const SrcLoc &loc) : ExprNode(loc), name_(move(name)) {}

  const string &name() const { return name_; }
  // Finds the declaration this name refers to, binds it, and returns it.
  Bindings *resolve(CheckContext &);
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class OpExpr : public ExprNode {
public:
  // One operation tag avoids a separate subclass for every operator.
  enum OpCode {
    NEG,
    NOT,
    MULT,
    DIV,
    MOD,
    PLUS,
    MINUS,
    CONCAT,
    EQ,
    NE,
    LT,
    LE,
    GT,
    GE,
    AND,
    OR
  };

private:
  OpCode op_;
  vector<unique_ptr<ExprNode>> args_;

public:
  OpExpr(OpCode op, ExprNode *arg, const SrcLoc &loc);
  OpExpr(OpCode op, ExprNode *left, ExprNode *right, const SrcLoc &loc);

  OpCode op() const { return op_; }
  unsigned arity() const { return args_.size(); }
  const ExprNode *arg(unsigned i) const {
    return i < args_.size() ? args_[i].get() : nullptr;
  }
  ExprNode *arg(unsigned i) {
    return i < args_.size() ? args_[i].get() : nullptr;
  }

  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

// The operator as written in source ("+", "++", "&&"), for printing and
// messages.
const char *opText(OpExpr::OpCode op);

class InvocationExpr : public ExprNode {
private:
  unique_ptr<ExprNode> callee_;
  vector<unique_ptr<ExprNode>> args_;
  // Checked instantiation, including nested parameter and result types.
  const Type *callType_ = nullptr;

public:
  InvocationExpr(ExprNode *callee, vector<ExprNode *> *args, const SrcLoc &loc);

  const ExprNode *callee() const { return callee_.get(); }
  ExprNode *callee() { return callee_.get(); }
  unsigned arity() const { return args_.size(); }
  const ExprNode *arg(unsigned i) const {
    return i < args_.size() ? args_[i].get() : nullptr;
  }
  ExprNode *arg(unsigned i) {
    return i < args_.size() ? args_[i].get() : nullptr;
  }

  void addArg(ExprNode *arg) { args_.emplace_back(arg); }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

// Aggregate literals own their component expressions.  A tuple is a pair;
// lists and dictionaries may be empty.
class ListExpr : public ExprNode {
private:
  vector<unique_ptr<ExprNode>> elems_;

public:
  ListExpr(vector<ExprNode *> *elems, const SrcLoc &loc);
  unsigned size() const { return elems_.size(); }
  ExprNode *elem(unsigned i) { return elems_[i].get(); }
  const ExprNode *elem(unsigned i) const { return elems_[i].get(); }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class TupleExpr : public ExprNode {
private:
  vector<unique_ptr<ExprNode>> elems_;

public:
  TupleExpr(vector<ExprNode *> *elems, const SrcLoc &loc);
  unsigned size() const { return elems_.size(); }
  ExprNode *elem(unsigned i) { return elems_[i].get(); }
  const ExprNode *elem(unsigned i) const { return elems_[i].get(); }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class DictExpr : public ExprNode {
private:
  vector<pair<unique_ptr<ExprNode>, unique_ptr<ExprNode>>> entries_;

public:
  DictExpr(vector<pair<ExprNode *, ExprNode *>> *entries, const SrcLoc &loc);
  unsigned size() const { return entries_.size(); }
  ExprNode *key(unsigned i) { return entries_[i].first.get(); }
  ExprNode *value(unsigned i) { return entries_[i].second.get(); }
  const ExprNode *key(unsigned i) const { return entries_[i].first.get(); }
  const ExprNode *value(unsigned i) const { return entries_[i].second.get(); }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class ShellWordExpr : public ExprNode {
private:
  string text_;

public:
  ShellWordExpr(string text, const SrcLoc &loc)
      : ExprNode(loc), text_(move(text)) {}

  const string &text() const { return text_; }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

// Command substitution contributes a string-valued expression.
class CaptureExpr : public ExprNode {
private:
  unique_ptr<CmdNode> cmd_;

public:
  CaptureExpr(CmdNode *cmd, const SrcLoc &loc) : ExprNode(loc), cmd_(cmd) {}

  const CmdNode *cmd() const { return cmd_.get(); }
  CmdNode *cmd() { return cmd_.get(); }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

// A command used as a Boolean condition is an expression node.
class CmdCondExpr : public ExprNode {
private:
  unique_ptr<CmdNode> cmd_;

public:
  CmdCondExpr(CmdNode *cmd, const SrcLoc &loc) : ExprNode(loc), cmd_(cmd) {}

  const CmdNode *cmd() const { return cmd_.get(); }
  CmdNode *cmd() { return cmd_.get(); }
  const Type *check(CheckContext &) override;
  Value eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
  void printCond(ostream &out, int indent = 0) const override;
};

// Parameters are objects so later phases can attach individual information.
class Param : public ProgramElem, public Bound {
private:
  string name_;

public:
  Param(string name, const SrcLoc &loc) : ProgramElem(loc), name_(move(name)) {}

  const string &name() const { return name_; }
  void print(ostream &out, int indent = 0) const override;
};

class CompoundStmt : public StmtNode {
private:
  vector<unique_ptr<StmtNode>> stmts_;

public:
  CompoundStmt(vector<StmtNode *> *stmts, const SrcLoc &loc);

  unsigned size() const { return stmts_.size(); }
  const StmtNode *stmt(unsigned i) const {
    return i < stmts_.size() ? stmts_[i].get() : nullptr;
  }
  StmtNode *stmt(unsigned i) {
    return i < stmts_.size() ? stmts_[i].get() : nullptr;
  }

  void add(StmtNode *stmt) { stmts_.emplace_back(stmt); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class AssignStmt : public StmtNode {
private:
  unique_ptr<VarExpr> target_;
  unique_ptr<ExprNode> value_;

public:
  AssignStmt(VarExpr *target, ExprNode *value, const SrcLoc &loc)
      : StmtNode(loc), target_(target), value_(value) {}

  const VarExpr *target() const { return target_.get(); }
  VarExpr *target() { return target_.get(); }
  const ExprNode *value() const { return value_.get(); }
  ExprNode *value() { return value_.get(); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class ExprStmt : public StmtNode {
private:
  unique_ptr<ExprNode> expr_;
  // Borrowed checked type: void calls have no result to display.
  const Type *resultType_ = nullptr;

public:
  ExprStmt(ExprNode *expr, const SrcLoc &loc) : StmtNode(loc), expr_(expr) {}

  const ExprNode *expr() const { return expr_.get(); }
  ExprNode *expr() { return expr_.get(); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class ReturnStmt : public StmtNode {
private:
  unique_ptr<ExprNode> expr_;

public:
  ReturnStmt(ExprNode *expr, const SrcLoc &loc) : StmtNode(loc), expr_(expr) {}

  const ExprNode *expr() const { return expr_.get(); }
  ExprNode *expr() { return expr_.get(); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

// A command used as a statement is wrapped in a statement node.
class CmdStmt : public StmtNode {
private:
  unique_ptr<CmdNode> cmd_;

public:
  CmdStmt(CmdNode *cmd, const SrcLoc &loc) : StmtNode(loc), cmd_(cmd) {}

  const CmdNode *cmd() const { return cmd_.get(); }
  CmdNode *cmd() { return cmd_.get(); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class IfStmt : public StmtNode {
private:
  unique_ptr<ExprNode> cond_;
  unique_ptr<CompoundStmt> then_;
  unique_ptr<StmtNode> else_;

public:
  // An elif is represented by another IfStmt in the else branch.
  IfStmt(ExprNode *cond, CompoundStmt *thenStmt, StmtNode *elseStmt,
         const SrcLoc &loc)
      : StmtNode(loc), cond_(cond), then_(thenStmt), else_(elseStmt) {}

  const ExprNode *cond() const { return cond_.get(); }
  ExprNode *cond() { return cond_.get(); }
  const CompoundStmt *thenStmt() const { return then_.get(); }
  CompoundStmt *thenStmt() { return then_.get(); }
  const StmtNode *elseStmt() const { return else_.get(); }
  StmtNode *elseStmt() { return else_.get(); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class WhileStmt : public StmtNode {
private:
  unique_ptr<ExprNode> cond_;
  unique_ptr<CompoundStmt> body_;

public:
  WhileStmt(ExprNode *cond, CompoundStmt *body, const SrcLoc &loc)
      : StmtNode(loc), cond_(cond), body_(body) {}

  const ExprNode *cond() const { return cond_.get(); }
  ExprNode *cond() { return cond_.get(); }
  const CompoundStmt *body() const { return body_.get(); }
  CompoundStmt *body() { return body_.get(); }
  Flow check(CheckContext &) override;
  void eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class BreakStmt : public StmtNode {
public:
  explicit BreakStmt(const SrcLoc &loc) : StmtNode(loc) {}
  Flow check(CheckContext &) override;
  void print(ostream &out, int indent = 0) const override;
};

class ContinueStmt : public StmtNode {
public:
  explicit ContinueStmt(const SrcLoc &loc) : StmtNode(loc) {}
  Flow check(CheckContext &) override;
  void print(ostream &out, int indent = 0) const override;
};

class DefStmt : public StmtNode, public Bound {
private:
  string name_;
  vector<unique_ptr<Param>> params_;
  unique_ptr<CompoundStmt> body_;

protected:
  DefStmt(string name, vector<Param *> *params, CompoundStmt *body,
          const SrcLoc &loc);
  void printDef(ostream &out, const char *keyword, int indent) const;

public:
  const string &name() const { return name_; }
  unsigned arity() const { return params_.size(); }
  const Param *param(unsigned i) const {
    return i < params_.size() ? params_[i].get() : nullptr;
  }
  Param *param(unsigned i) {
    return i < params_.size() ? params_[i].get() : nullptr;
  }
  const CompoundStmt *body() const { return body_.get(); }
  CompoundStmt *body() { return body_.get(); }
  // Checking publishes definitions; executing a declaration does not call it.
  void eval(EvalContext &) const override {}
};

class FunDefStmt : public DefStmt {
public:
  FunDefStmt(string name, vector<Param *> *params, CompoundStmt *body,
             const SrcLoc &loc)
      : DefStmt(move(name), params, body, loc) {}
  Flow check(CheckContext &) override;
  void print(ostream &out, int indent = 0) const override;
};

class CmdDefStmt : public DefStmt {
private:
  // Fallback when argv is not a named parameter; excluded from arity.
  Param argv_;

public:
  CmdDefStmt(string name, vector<Param *> *params, CompoundStmt *body,
             const SrcLoc &loc)
      : DefStmt(move(name), params, body, loc), argv_("argv", loc) {}
  const Param *argv() const {
    for (unsigned i = 0; i < arity(); ++i)
      if (param(i)->name() == "argv")
        return param(i);
    return &argv_;
  }
  Param *argv() {
    for (unsigned i = 0; i < arity(); ++i)
      if (param(i)->name() == "argv")
        return param(i);
    return &argv_;
  }
  Flow check(CheckContext &) override;
  void print(ostream &out, int indent = 0) const override;
};

class PrimitiveCmd : public CmdNode {
private:
  unique_ptr<ExprNode> head_;
  vector<unique_ptr<ExprNode>> args_;

public:
  PrimitiveCmd(ExprNode *head, vector<ExprNode *> *args, const SrcLoc &loc);

  const ExprNode *head() const { return head_.get(); }
  ExprNode *head() { return head_.get(); }
  unsigned arity() const { return args_.size(); }
  const ExprNode *arg(unsigned i) const {
    return i < args_.size() ? args_[i].get() : nullptr;
  }
  ExprNode *arg(unsigned i) {
    return i < args_.size() ? args_[i].get() : nullptr;
  }

  void addArg(ExprNode *arg) { args_.emplace_back(arg); }
  void check(CheckContext &) override;
  int eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class OpCmd : public CmdNode {
public:
  // Command operators also share one tagged node class.
  enum OpCode { PIPE, AND, OR, BACKGROUND };

private:
  OpCode op_;
  vector<unique_ptr<CmdNode>> args_;

public:
  OpCmd(OpCode op, CmdNode *arg, const SrcLoc &loc);
  OpCmd(OpCode op, CmdNode *left, CmdNode *right, const SrcLoc &loc);

  OpCode op() const { return op_; }
  unsigned arity() const { return args_.size(); }
  const CmdNode *arg(unsigned i) const {
    return i < args_.size() ? args_[i].get() : nullptr;
  }
  CmdNode *arg(unsigned i) {
    return i < args_.size() ? args_[i].get() : nullptr;
  }

  void check(CheckContext &) override;
  int eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

class FileRedirCmd : public CmdNode {
public:
  enum RedirType { INPUT, OUTPUT, APPEND };

private:
  RedirType type_;
  unique_ptr<CmdNode> cmd_;
  unique_ptr<ExprNode> file_;

public:
  FileRedirCmd(RedirType type, CmdNode *cmd, ExprNode *file, const SrcLoc &loc)
      : CmdNode(loc), type_(type), cmd_(cmd), file_(file) {}

  RedirType type() const { return type_; }
  const CmdNode *cmd() const { return cmd_.get(); }
  CmdNode *cmd() { return cmd_.get(); }
  const ExprNode *file() const { return file_.get(); }
  ExprNode *file() { return file_.get(); }
  void check(CheckContext &) override;
  int eval(EvalContext &) const override;
  void print(ostream &out, int indent = 0) const override;
};

#endif
