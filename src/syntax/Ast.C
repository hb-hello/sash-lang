#include "Ast.h"

#include <utility>

using namespace std;

static void pad(ostream &out, int indent)
{
   for (int i = 0; i < indent; ++i)
      out << ' ';
}

static const char *opText(OpExpr::OpCode op)
{
   switch (op) {
   case OpExpr::NEG:    return "-";
   case OpExpr::NOT:    return "!";
   case OpExpr::MULT:   return "*";
   case OpExpr::DIV:    return "/";
   case OpExpr::MOD:    return "%";
   case OpExpr::PLUS:   return "+";
   case OpExpr::MINUS:  return "-";
   case OpExpr::CONCAT: return "++";
   case OpExpr::EQ:     return "==";
   case OpExpr::NE:     return "!=";
   case OpExpr::LT:     return "<";
   case OpExpr::LE:     return "<=";
   case OpExpr::GT:     return ">";
   case OpExpr::GE:     return ">=";
   case OpExpr::AND:    return "&&";
   case OpExpr::OR:     return "||";
   }
   return "";
}

static const char *opText(OpCmd::OpCode op)
{
   switch (op) {
   case OpCmd::PIPE:       return "|";
   case OpCmd::AND:        return "&&";
   case OpCmd::OR:         return "||";
   case OpCmd::BACKGROUND: return "&";
   }
   return "";
}

static const char *redirText(FileRedirCmd::RedirType type)
{
   switch (type) {
   case FileRedirCmd::INPUT:  return "<";
   case FileRedirCmd::OUTPUT: return ">";
   case FileRedirCmd::APPEND: return ">>";
   }
   return "";
}

// A body opens a new line and indents; an empty one contributes no line, so
// that `if c then` with nothing in it does not print a blank line before `fi`.
static bool isEmptyBody(const StmtNode *body)
{
   if (body == nullptr)
      return true;
   const CompoundStmt *block = dynamic_cast<const CompoundStmt *>(body);
   return block != nullptr && block->size() == 0;
}

static void printBody(ostream &out, const StmtNode *body, int indent)
{
   if (isEmptyBody(body))
      return;
   out << '\n';
   body->print(out, indent);
}

// An expression used where command syntax is the default is parenthesized to
// show it was in expression mode. CmdCondExpr overrides this.
void ExprNode::printCond(ostream &out, int indent) const
{
   out << '(';
   print(out, indent);
   out << ')';
}

void ValueExpr::print(ostream &out, int) const
{
   value_.print(out);
}

void VarExpr::print(ostream &out, int) const
{
   out << name_;
}

OpExpr::OpExpr(OpCode op, ExprNode *arg, const SrcLoc &loc)
   : ExprNode(loc), op_(op)
{
   args_.emplace_back(arg);
}

OpExpr::OpExpr(OpCode op, ExprNode *left, ExprNode *right, const SrcLoc &loc)
   : ExprNode(loc), op_(op)
{
   args_.emplace_back(left);
   args_.emplace_back(right);
}

void OpExpr::print(ostream &out, int) const
{
   out << '(';
   if (args_.size() == 1) {
      out << opText(op_);
      args_[0]->print(out);
   } else {
      args_[0]->print(out);
      out << ' ' << opText(op_) << ' ';
      args_[1]->print(out);
   }
   out << ')';
}

InvocationExpr::InvocationExpr(ExprNode *callee, vector<ExprNode *> *args,
                               const SrcLoc &loc)
   : ExprNode(loc), callee_(callee)
{
   if (args == nullptr)
      return;
   for (ExprNode *arg : *args)
      args_.emplace_back(arg);
   delete args;
}

void InvocationExpr::print(ostream &out, int) const
{
   out << '(';
   callee_->print(out);
   for (const unique_ptr<ExprNode> &arg : args_) {
      out << ' ';
      arg->print(out);
   }
   out << ')';
}

ListExpr::ListExpr(vector<ExprNode *> *elems, const SrcLoc &loc)
   : ExprNode(loc)
{
   if (elems == nullptr)
      return;
   for (ExprNode *elem : *elems)
      elems_.emplace_back(elem);
   delete elems;
}

void ListExpr::print(ostream &out, int) const
{
   out << '[';
   for (unsigned i = 0; i < elems_.size(); ++i) {
      if (i > 0)
         out << ", ";
      elems_[i]->print(out);
   }
   out << ']';
}

TupleExpr::TupleExpr(vector<ExprNode *> *elems, const SrcLoc &loc)
   : ExprNode(loc)
{
   if (elems == nullptr)
      return;
   for (ExprNode *elem : *elems)
      elems_.emplace_back(elem);
   delete elems;
}

void TupleExpr::print(ostream &out, int) const
{
   out << '(';
   for (unsigned i = 0; i < elems_.size(); ++i) {
      if (i > 0)
         out << ", ";
      elems_[i]->print(out);
   }
   out << ')';
}

DictExpr::DictExpr(vector<pair<ExprNode *, ExprNode *>> *entries,
                   const SrcLoc &loc)
   : ExprNode(loc)
{
   if (entries == nullptr)
      return;
   for (const pair<ExprNode *, ExprNode *> &entry : *entries)
      entries_.emplace_back(entry.first, entry.second);
   delete entries;
}

// The empty dict prints as `{:}`.
void DictExpr::print(ostream &out, int) const
{
   if (entries_.empty()) {
      out << "{:}";
      return;
   }
   out << '{';
   for (unsigned i = 0; i < entries_.size(); ++i) {
      if (i > 0)
         out << ", ";
      entries_[i].first->print(out);
      out << ": ";
      entries_[i].second->print(out);
   }
   out << '}';
}

void ShellWordExpr::print(ostream &out, int) const
{
   out << '`' << text_ << '`';
}

void CaptureExpr::print(ostream &out, int) const
{
   out << "$(";
   cmd_->print(out);
   out << ')';
}

void CmdCondExpr::print(ostream &out, int) const
{
   cmd_->print(out);
}

void CmdCondExpr::printCond(ostream &out, int) const
{
   cmd_->print(out);
}

void Param::print(ostream &out, int) const
{
   out << name_;
}

CompoundStmt::CompoundStmt(vector<StmtNode *> *stmts, const SrcLoc &loc)
   : StmtNode(loc)
{
   if (stmts == nullptr)
      return;
   // Error recovery and blank lines yield null statements; drop them so that
   // size() reports what will actually be printed.
   for (StmtNode *stmt : *stmts)
      if (stmt != nullptr)
         stmts_.emplace_back(stmt);
   delete stmts;
}

void CompoundStmt::print(ostream &out, int indent) const
{
   bool first = true;
   for (const unique_ptr<StmtNode> &stmt : stmts_) {
      if (stmt == nullptr)
         continue;
      if (!first)
         out << '\n';
      stmt->print(out, indent);
      first = false;
   }
}

void AssignStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   target_->print(out);
   out << " = ";
   value_->print(out);
}

void ExprStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   expr_->printCond(out);
}

void ReturnStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   out << "return";
   if (expr_ != nullptr) {
      out << ' ';
      expr_->print(out);
   }
}

void CmdStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   cmd_->print(out);
}

void IfStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   out << "if ";
   cond_->printCond(out);
   out << " then";
   printBody(out, then_.get(), indent + 3);
   if (else_ != nullptr) {
      out << '\n';
      pad(out, indent);
      out << "else";
      printBody(out, else_.get(), indent + 3);
   }
   out << '\n';
   pad(out, indent);
   out << "fi";
}

void WhileStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   out << "while ";
   cond_->printCond(out);
   out << " do";
   printBody(out, body_.get(), indent + 3);
   out << '\n';
   pad(out, indent);
   out << "done";
}

void BreakStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   out << "break";
}

void ContinueStmt::print(ostream &out, int indent) const
{
   pad(out, indent);
   out << "continue";
}

DefStmt::DefStmt(string name, vector<Param *> *params, CompoundStmt *body,
                 const SrcLoc &loc)
   : StmtNode(loc), name_(move(name)), body_(body)
{
   if (params == nullptr)
      return;
   for (Param *param : *params)
      params_.emplace_back(param);
   delete params;
}

void DefStmt::printDef(ostream &out, const char *keyword, int indent) const
{
   pad(out, indent);
   out << keyword << ' ' << name_ << '(';
   for (unsigned i = 0; i < params_.size(); ++i) {
      if (i > 0)
         out << ", ";
      params_[i]->print(out);
   }
   out << ')';
   printBody(out, body_.get(), indent + 3);
   out << '\n';
   pad(out, indent);
   out << "end";
}

void FunDefStmt::print(ostream &out, int indent) const
{
   printDef(out, "fun", indent);
}

void CmdDefStmt::print(ostream &out, int indent) const
{
   printDef(out, "cmd", indent);
}

PrimitiveCmd::PrimitiveCmd(ExprNode *head, vector<ExprNode *> *args,
                           const SrcLoc &loc)
   : CmdNode(loc), head_(head)
{
   if (args == nullptr)
      return;
   for (ExprNode *arg : *args)
      args_.emplace_back(arg);
   delete args;
}

// A command argument or redirection target. A parenthesized name or literal
// keeps its parentheses, since written bare it would be a word; any other
// parenthesized expression already prints its own.
static void printCmdArg(ostream &out, const ExprNode *arg)
{
   bool wrap = arg->parenthesized()
               && (dynamic_cast<const VarExpr *>(arg) != nullptr
                   || dynamic_cast<const ValueExpr *>(arg) != nullptr);
   if (wrap)
      out << '(';
   arg->print(out);
   if (wrap)
      out << ')';
}

void PrimitiveCmd::print(ostream &out, int) const
{
   head_->print(out);
   for (const unique_ptr<ExprNode> &arg : args_) {
      out << ' ';
      printCmdArg(out, arg.get());
   }
}

OpCmd::OpCmd(OpCode op, CmdNode *arg, const SrcLoc &loc)
   : CmdNode(loc), op_(op)
{
   args_.emplace_back(arg);
}

OpCmd::OpCmd(OpCode op, CmdNode *left, CmdNode *right, const SrcLoc &loc)
   : CmdNode(loc), op_(op)
{
   args_.emplace_back(left);
   args_.emplace_back(right);
}

void OpCmd::print(ostream &out, int) const
{
   out << '(';
   args_[0]->print(out);
   if (args_.size() == 1) {
      // Background is postfix: (cmd &)
      out << ' ' << opText(op_);
   } else {
      out << ' ' << opText(op_) << ' ';
      args_[1]->print(out);
   }
   out << ')';
}

void FileRedirCmd::print(ostream &out, int) const
{
   out << '(';
   cmd_->print(out);
   out << ' ' << redirText(type_) << ' ';
   printCmdArg(out, file_.get());
   out << ')';
}
