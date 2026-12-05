%{
#include "Ast.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

extern int yylex();
void yyerror(const char *message);      /* defined in driver.cpp */

CompoundStmt *parseTree = nullptr;
%}

/* parser.hpp is included by driver.cpp and lexer.l, so it has to carry the
   declarations the semantic value union refers to. */
%code requires {
   #include "Ast.h"

   #include <string>
   #include <vector>
}

%locations
%define parse.error verbose

/* Emitted after YYLTYPE exists, which the prologue above predates. */
%code {
   static SrcLoc at(const YYLTYPE &loc)
   {
      return SrcLoc("", loc.first_line, loc.first_column);
   }
}

%union {
   long                      num;
   std::string              *str;
   ExprNode                 *expr;
   StmtNode                 *stmt;
   CmdNode                  *cmd;
   CompoundStmt             *block;
   Param                    *param;
   std::vector<ExprNode *>  *exprs;
   std::vector<StmtNode *>  *stmts;
   std::vector<Param *>     *params;
   std::vector<std::pair<ExprNode *, ExprNode *>>  *entries;
}

%token <num> INTEGER
%token <str> STRING IDENTIFIER WORD
%token TRUE FALSE

%token IF THEN ELIF ELSE FI
%token WHILE DO DONE
%token FUN CMD END RETURN BREAK CONTINUE

%token LPAREN RPAREN COMMA ASSIGN EOL CMDSUB
%token LBRACKET RBRACKET LBRACE RBRACE COLON

%token PLUS MINUS MULTIPLY DIVIDE MODULO CONCAT
%token EQUAL NOT_EQUAL LESS LESS_EQUAL GREATER GREATER_EQUAL
%token AND OR NOT

%token PIPE CMD_AND CMD_OR BACKGROUND
%token REDIR_IN REDIR_OUT REDIR_APPEND

/* Only the arithmetic level is precedence-driven; the looser levels are
   separate nonterminals so that an application's arguments form a flat list
   instead of nesting. APPLY keeps juxtaposition looser than arithmetic, so
   `f 1 + 2` is `f (1 + 2)`. */
%precedence APPLY
%left       PLUS MINUS CONCAT
%left       MULTIPLY DIVIDE MODULO
%right      UMINUS NOT

%type <block>  body
%type <stmts>  stmt_list
%type <stmt>   stmt simple_stmt compound_stmt if_stmt while_stmt def_stmt
%type <stmt>   else_part
%type <expr>   cond expr or_expr and_expr cmp_expr app_expr application
%type <expr>   arith arg_arith primary
%type <expr>   capture cmd_head cmd_arg
%type <exprs>  arg_list cmd_args expr_seq
%type <entries> dict_seq
%type <cmd>    pipeline and_or_cmd pipe_cmd redir_cmd simple_cmd
%type <params> param_list param_seq

%destructor { delete $$; }  <str> <expr> <stmt> <cmd> <block>
%destructor {
               if ($$ != nullptr) {
                  for (auto *p : *$$) delete p;
                  delete $$;
               }
            }  <exprs> <stmts> <params>
%destructor {
               if ($$ != nullptr) {
                  for (auto &e : *$$) { delete e.first; delete e.second; }
                  delete $$;
               }
            }  <entries>

/* Every conflict resolves to shift, which is the reading we want:
     17  "a list may end here or continue" (statement, command and argument
         lists), the greedy reading;
     18  `-f` or `!f` followed by one of the 9 tokens that can start an
         argument: shifting makes the unary operator cover the whole
         application, `-f 1` is `(-(f 1))` (see app_expr).
   The count is pinned so a new conflict breaks the build instead of silently
   resolving. */
%expect 35

%start program

%%

program
   : stmt_list                  { parseTree = new CompoundStmt($1, at(@$)); }
   ;

/* A newline or ';' is an empty statement rather than a required terminator,
   which is what lets a whole construct sit on one line: `if c then x fi`. */
stmt_list
   : %empty                     { $$ = new std::vector<StmtNode *>; }
   | stmt_list stmt             { $$ = $1;
                                  if ($2 != nullptr) $$->push_back($2); }
   ;

stmt
   : EOL                        { $$ = nullptr; }
   | simple_stmt                { $$ = $1; }
   | compound_stmt              { $$ = $1; }
   | error EOL                  { yyerrok; $$ = nullptr; }
   ;

simple_stmt
   : IDENTIFIER ASSIGN expr     { $$ = new AssignStmt(new VarExpr(std::move(*$1), at(@1)),
                                                      $3, at(@1));
                                  delete $1; }
   | RETURN expr                { $$ = new ReturnStmt($2, at(@1)); }
   | RETURN                     { $$ = new ReturnStmt(nullptr, at(@1)); }
   | BREAK                      { $$ = new BreakStmt(at(@1)); }
   | CONTINUE                   { $$ = new ContinueStmt(at(@1)); }
   | LPAREN expr RPAREN         { $$ = new ExprStmt($2, at(@1)); }
   | pipeline                   { $$ = new CmdStmt($1, at(@1)); }
   ;

compound_stmt
   : if_stmt
   | while_stmt
   | def_stmt
   ;

body
   : stmt_list                  { $$ = new CompoundStmt($1, at(@$)); }
   ;

if_stmt
   : IF cond THEN body else_part FI
                                { $$ = new IfStmt($2, $4, $5, at(@1)); }
   ;

/* An elif becomes a nested IfStmt in the else branch. */
else_part
   : %empty                     { $$ = nullptr; }
   | ELSE body                  { $$ = $2; }
   | ELIF cond THEN body else_part
                                { $$ = new IfStmt($2, $4, $5, at(@1)); }
   ;

while_stmt
   : WHILE cond DO body DONE    { $$ = new WhileStmt($2, $4, at(@1)); }
   ;

def_stmt
   : FUN IDENTIFIER LPAREN param_list RPAREN body END
                                { $$ = new FunDefStmt(std::move(*$2), $4, $6, at(@1));
                                  delete $2; }
   | CMD IDENTIFIER LPAREN param_list RPAREN body END
                                { $$ = new CmdDefStmt(std::move(*$2), $4, $6, at(@1));
                                  delete $2; }
   ;

param_list
   : %empty                     { $$ = new std::vector<Param *>; }
   | param_seq                  { $$ = $1; }
   ;

param_seq
   : IDENTIFIER                 { $$ = new std::vector<Param *>;
                                  $$->push_back(new Param(std::move(*$1), at(@1)));
                                  delete $1; }
   | param_seq COMMA IDENTIFIER { $$ = $1;
                                  $$->push_back(new Param(std::move(*$3), at(@3)));
                                  delete $3; }
   ;

/* A condition is either a parenthesized expression or a command whose exit
   status is the truth value. */
cond
   : LPAREN expr RPAREN         { $$ = $2; }
   | pipeline                   { $$ = new CmdCondExpr($1, at(@1)); }
   ;

pipeline
   : and_or_cmd
   | and_or_cmd BACKGROUND      { $$ = new OpCmd(OpCmd::BACKGROUND, $1, at(@2)); }
   ;

and_or_cmd
   : pipe_cmd
   | and_or_cmd CMD_AND pipe_cmd
                                { $$ = new OpCmd(OpCmd::AND, $1, $3, at(@2)); }
   | and_or_cmd CMD_OR pipe_cmd { $$ = new OpCmd(OpCmd::OR, $1, $3, at(@2)); }
   ;

pipe_cmd
   : redir_cmd
   | pipe_cmd PIPE redir_cmd    { $$ = new OpCmd(OpCmd::PIPE, $1, $3, at(@2)); }
   ;

redir_cmd
   : simple_cmd
   | redir_cmd REDIR_IN cmd_arg { $$ = new FileRedirCmd(FileRedirCmd::INPUT,
                                                        $1, $3, at(@2)); }
   | redir_cmd REDIR_OUT cmd_arg
                                { $$ = new FileRedirCmd(FileRedirCmd::OUTPUT,
                                                        $1, $3, at(@2)); }
   | redir_cmd REDIR_APPEND cmd_arg
                                { $$ = new FileRedirCmd(FileRedirCmd::APPEND,
                                                        $1, $3, at(@2)); }
   ;

simple_cmd
   : cmd_head                   { $$ = new PrimitiveCmd($1, nullptr, at(@1)); }
   | cmd_head cmd_args          { $$ = new PrimitiveCmd($1, $2, at(@1)); }
   ;

cmd_head
   : IDENTIFIER                 { $$ = new VarExpr(std::move(*$1), at(@1)); delete $1; }
   | WORD                       { $$ = new ShellWordExpr(std::move(*$1), at(@1)); delete $1; }
   | capture                    { $$ = $1; }
   ;

cmd_args
   : cmd_arg                    { $$ = new std::vector<ExprNode *>;
                                  $$->push_back($1); }
   | cmd_args cmd_arg           { $$ = $1; $$->push_back($2); }
   ;

cmd_arg
   : IDENTIFIER                 { $$ = new VarExpr(std::move(*$1), at(@1)); delete $1; }
   | WORD                       { $$ = new ShellWordExpr(std::move(*$1), at(@1)); delete $1; }
   | STRING                     { $$ = new ValueExpr(Literal(*$1), at(@1)); delete $1; }
   | INTEGER                    { $$ = new ValueExpr(Literal($1), at(@1)); }
   | capture                    { $$ = $1; }
   | LPAREN expr RPAREN         { $$ = $2; $$->setParenthesized(); }
   ;

capture
   : CMDSUB pipeline RPAREN     { $$ = new CaptureExpr($2, at(@1)); }
   ;

expr
   : or_expr
   ;

or_expr
   : and_expr
   | or_expr OR and_expr        { $$ = new OpExpr(OpExpr::OR, $1, $3, at(@2)); }
   ;

and_expr
   : cmp_expr
   | and_expr AND cmp_expr      { $$ = new OpExpr(OpExpr::AND, $1, $3, at(@2)); }
   ;

cmp_expr
   : app_expr
   | cmp_expr EQUAL app_expr    { $$ = new OpExpr(OpExpr::EQ, $1, $3, at(@2)); }
   | cmp_expr NOT_EQUAL app_expr
                                { $$ = new OpExpr(OpExpr::NE, $1, $3, at(@2)); }
   | cmp_expr LESS app_expr     { $$ = new OpExpr(OpExpr::LT, $1, $3, at(@2)); }
   | cmp_expr LESS_EQUAL app_expr
                                { $$ = new OpExpr(OpExpr::LE, $1, $3, at(@2)); }
   | cmp_expr GREATER app_expr  { $$ = new OpExpr(OpExpr::GT, $1, $3, at(@2)); }
   | cmp_expr GREATER_EQUAL app_expr
                                { $$ = new OpExpr(OpExpr::GE, $1, $3, at(@2)); }
   ;

/* Application is one level looser than arithmetic, so its callee is a whole
   arithmetic expression just like each argument: `f + g x` is `((f + g) x)`
   and `f 1 + 2` is `(f (1 + 2))`.

   A leading unary operator still takes the whole application as its operand:
   `-f 1` is `(-(f 1))` while `-x * y` is `((-x) * y)`. After `- f` the parser
   sees an argument coming and must choose between reducing `-f` as the callee
   and shifting the argument; that shift/reduce conflict resolves to shift,
   which is the reading we want. An operator after `- f` is still decided by
   precedence, so `-f + g x` is `(((-f) + g) x)`. */
app_expr
   : arith
   | application
   | MINUS application %prec UMINUS
                                { $$ = new OpExpr(OpExpr::NEG, $2, at(@1)); }
   | NOT application            { $$ = new OpExpr(OpExpr::NOT, $2, at(@1)); }
   ;

application
   : arith arg_list             { $$ = new InvocationExpr($1, $2, at(@1)); }
   ;

/* An argument may not begin with '-': after the callee, a '-' is always
   subtraction, so `a - b` never becomes `a` applied to `-b`. Write `f (-x)`
   to pass a negative argument. */
arg_list
   : arg_arith          %prec APPLY
                                { $$ = new std::vector<ExprNode *>;
                                  $$->push_back($1); }
   | arg_list arg_arith %prec APPLY
                                { $$ = $1; $$->push_back($2); }
   ;

arith
   : arith PLUS arith           { $$ = new OpExpr(OpExpr::PLUS, $1, $3, at(@2)); }
   | arith MINUS arith          { $$ = new OpExpr(OpExpr::MINUS, $1, $3, at(@2)); }
   | arith CONCAT arith         { $$ = new OpExpr(OpExpr::CONCAT, $1, $3, at(@2)); }
   | arith MULTIPLY arith       { $$ = new OpExpr(OpExpr::MULT, $1, $3, at(@2)); }
   | arith DIVIDE arith         { $$ = new OpExpr(OpExpr::DIV, $1, $3, at(@2)); }
   | arith MODULO arith         { $$ = new OpExpr(OpExpr::MOD, $1, $3, at(@2)); }
   | MINUS arith %prec UMINUS   { $$ = new OpExpr(OpExpr::NEG, $2, at(@1)); }
   | NOT arith                  { $$ = new OpExpr(OpExpr::NOT, $2, at(@1)); }
   | primary
   ;

/* arith minus the forms that start with a unary '-'. Only the leftmost
   operand differs; right operands are ordinary arith. */
arg_arith
   : arg_arith PLUS arith       { $$ = new OpExpr(OpExpr::PLUS, $1, $3, at(@2)); }
   | arg_arith MINUS arith      { $$ = new OpExpr(OpExpr::MINUS, $1, $3, at(@2)); }
   | arg_arith CONCAT arith     { $$ = new OpExpr(OpExpr::CONCAT, $1, $3, at(@2)); }
   | arg_arith MULTIPLY arith   { $$ = new OpExpr(OpExpr::MULT, $1, $3, at(@2)); }
   | arg_arith DIVIDE arith     { $$ = new OpExpr(OpExpr::DIV, $1, $3, at(@2)); }
   | arg_arith MODULO arith     { $$ = new OpExpr(OpExpr::MOD, $1, $3, at(@2)); }
   | NOT arith                  { $$ = new OpExpr(OpExpr::NOT, $2, at(@1)); }
   | primary
   ;

primary
   : INTEGER                    { $$ = new ValueExpr(Literal($1), at(@1)); }
   | STRING                     { $$ = new ValueExpr(Literal(*$1), at(@1)); delete $1; }
   | TRUE                       { $$ = new ValueExpr(Literal(true), at(@1)); }
   | FALSE                      { $$ = new ValueExpr(Literal(false), at(@1)); }
   | IDENTIFIER                 { $$ = new VarExpr(std::move(*$1), at(@1)); delete $1; }
   | capture                    { $$ = $1; }
   | LPAREN expr RPAREN         { $$ = $2; }
   | LBRACKET RBRACKET          { $$ = new ListExpr(new std::vector<ExprNode *>, at(@1)); }
   | LBRACKET expr_seq RBRACKET { $$ = new ListExpr($2, at(@1)); }
   /* A tuple is exactly a pair. After `( expr` the lookahead decides: ')' is
      a parenthesized expression, ',' is a tuple. */
   | LPAREN expr COMMA expr RPAREN
                                { $$ = new TupleExpr(new std::vector<ExprNode *>{$2, $4},
                                                     at(@1)); }
   /* `{:}` is the empty dict; `{}` is not accepted. */
   | LBRACE COLON RBRACE        { $$ = new DictExpr(new std::vector<std::pair<ExprNode *, ExprNode *>>,
                                                    at(@1)); }
   | LBRACE dict_seq RBRACE     { $$ = new DictExpr($2, at(@1)); }
   ;

/* One or more comma-separated expressions: list elements. */
expr_seq
   : expr                       { $$ = new std::vector<ExprNode *>;
                                  $$->push_back($1); }
   | expr_seq COMMA expr        { $$ = $1; $$->push_back($3); }
   ;

/* One or more comma-separated `key: value` entries. */
dict_seq
   : expr COLON expr            { $$ = new std::vector<std::pair<ExprNode *, ExprNode *>>;
                                  $$->emplace_back($1, $3); }
   | dict_seq COMMA expr COLON expr
                                { $$ = $1; $$->emplace_back($3, $5); }
   ;

%%
