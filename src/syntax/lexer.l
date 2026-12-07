%option noinput
%option nounput
%option noyywrap

%{
  #include "parser.hpp"

  #include <cctype>
  #include <cstdio>
  #include <cstdlib>
  #include <string>
  #include <vector>

  void yyerror(const char *message);   /* defined in driver.cpp */

  static int curLine = 1;
  static int curColumn = 1;

  /* Start conditions saved by '(' and '$(' . A ')' restores the one on top,
     so an expression paren inside an assignment right-hand side returns to
     EXPR rather than to shell mode, and command substitutions nest. */
  static std::vector<int> ctx;

  /* Command position: the start of a logical line, which is also where an
     assignment target may appear. */
  static bool atCmdPos = true;

  /* The previous token was an identifier in command position, so a '=' here
     is the assignment operator rather than a word. */
  static bool assignPending = false;

  static bool emittedEofEol = false;

  /* Argument position: a command head has been read, so the statement
     keywords (if, while, fun, cmd, return, break, continue) are plain words
     here. Operators, '$(' and the block keywords lead to a new command head,
     where they are keywords again. */
  static bool inArgs = false;

  #define YY_USER_ACTION \
    { \
      yylloc.first_line = curLine; \
      yylloc.first_column = curColumn; \
      for (int _i = 0; _i < yyleng; ++_i) { \
        if (yytext[_i] == '\n') { ++curLine; curColumn = 1; } \
        else { ++curColumn; } \
      } \
      yylloc.last_line = curLine; \
      yylloc.last_column = curColumn; \
    }

  /* YY_USER_ACTION has already counted the whole match, so pushing text back
     has to give the columns back too. Nothing we push back is a newline. */
  #define PUSH_BACK_TO(n) \
    { \
      curColumn -= yyleng - (n); \
      yylloc.last_column = curColumn; \
      yyless(n); \
    }

  /* Lexical errors go through yyerror so that driver.cpp counts them and
     exits nonzero. The wording deliberately avoids the phrase the test suite
     greps for, which belongs to the parser's own diagnostics. */
  static void lexError(const char *message)
  {
    yyerror(message);
  }

  /* Defined after the rules: BEGIN and INITIAL do not exist this early. */
  static int endLogicalLine();
  static int exprKeyword(int token, bool opensStmt);

  static int idPrefixLen(const char *s)
  {
    if (!(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_'))
      return 0;
    int i = 1;
    while (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_')
      ++i;
    return i;
  }

  #define PLAIN(tok)   { atCmdPos = false; assignPending = false; return tok; }
  #define OPENS(tok)   { atCmdPos = true;  assignPending = false; inArgs = false; return tok; }
  /* A word-like token: whatever follows it in shell mode is an argument. */
  #define ARG(tok)     { atCmdPos = false; assignPending = false; inArgs = true; return tok; }
  /* An operator after which a new command head is expected. */
  #define HEAD(tok)    { atCmdPos = false; assignPending = false; inArgs = false; return tok; }
  /* A statement keyword: a keyword where a command may start, otherwise the
     identifier it spells, which as an argument is plain text. */
  #define STARTS(tok) \
    { \
      if (inArgs) { \
        yylval.str = new std::string(yytext, yyleng); \
        ARG(IDENTIFIER) \
      } \
      HEAD(tok) \
    }
%}

DIGIT   [0-9]
ID      [A-Za-z_][A-Za-z0-9_]*
/* Shell words stop at whitespace and the metacharacters. '=' is a word
   character, so `echo a=b` is one word; an assignment is recognized only in
   command position, by the word rule at the bottom of the file. */
WORDCH  [^ \t\n\"()|&<>;]

%x EXPR

%%

<INITIAL,EXPR>\\\n    { }
<INITIAL,EXPR>#.*     { }

<INITIAL,EXPR>\"([^\"\\\n]|\\.|\\\n)*\"   {
                                            std::string *text = new std::string;
                                            for (int i = 1; i < yyleng - 1; ++i) {
                                              if (yytext[i] == '\\' && yytext[i + 1] == '\n') {
                                                ++i;
                                                continue;
                                              }
                                              text->push_back(yytext[i]);
                                            }
                                            yylval.str = text;
                                            ARG(STRING)
                                          }
<INITIAL,EXPR>\"([^\"\\\n]|\\.|\\\n)*     {
                                            lexError("unterminated string literal");
                                            yylval.str = new std::string(yytext + 1, yyleng - 1);
                                            PLAIN(STRING)
                                          }

<INITIAL,EXPR>{DIGIT}+  { yylval.num = std::strtol(yytext, nullptr, 10); ARG(INTEGER) }

<INITIAL,EXPR>\$\( { ctx.push_back(YY_START); BEGIN(INITIAL); HEAD(CMDSUB) }
<INITIAL,EXPR>\(   { ctx.push_back(YY_START); BEGIN(EXPR);    PLAIN(LPAREN) }
<INITIAL,EXPR>\)   {
                     if (!ctx.empty()) {
                       BEGIN(ctx.back());
                       ctx.pop_back();
                     } else {
                       BEGIN(INITIAL);     /* stray ')': let the parser report it */
                     }
                     ARG(RPAREN)          /* a parenthesized word or capture */
                   }

<EXPR>true   PLAIN(TRUE)
<EXPR>false  PLAIN(FALSE)

 /* An assignment or return right-hand side runs to the end of its logical
    line, but a body may close on that same line: `if c then x = 1 fi`. With
    no paren open, these keywords end the expression; inside parens they are
    ordinary identifiers, which is what `while (!done) do` relies on. */
<EXPR>then  { return exprKeyword(THEN, true); }
<EXPR>else  { return exprKeyword(ELSE, true); }
<EXPR>elif  { return exprKeyword(ELIF, false); }
<EXPR>fi    { return exprKeyword(FI, true); }
<EXPR>do    { return exprKeyword(DO, true); }
<EXPR>done  { return exprKeyword(DONE, true); }
<EXPR>end   { return exprKeyword(END, true); }

<EXPR>\+\+ PLAIN(CONCAT)
<EXPR>==   PLAIN(EQUAL)
<EXPR>!=   PLAIN(NOT_EQUAL)
<EXPR><=   PLAIN(LESS_EQUAL)
<EXPR>>=   PLAIN(GREATER_EQUAL)
<EXPR>&&   PLAIN(AND)
<EXPR>\|\| PLAIN(OR)
<EXPR><    PLAIN(LESS)
<EXPR>>    PLAIN(GREATER)
<EXPR>\+   PLAIN(PLUS)
<EXPR>-    PLAIN(MINUS)
<EXPR>\*   PLAIN(MULTIPLY)
<EXPR>\/   PLAIN(DIVIDE)
<EXPR>%    PLAIN(MODULO)
<EXPR>!    PLAIN(NOT)
<EXPR>,    PLAIN(COMMA)
<EXPR>\[   PLAIN(LBRACKET)
<EXPR>\]   PLAIN(RBRACKET)
<EXPR>\{   PLAIN(LBRACE)
<EXPR>\}   PLAIN(RBRACE)
<EXPR>:    PLAIN(COLON)
<EXPR>{ID} { yylval.str = new std::string(yytext, yyleng); PLAIN(IDENTIFIER) }

 /* Keywords are reserved in shell mode, except that the statement keywords
    are plain words in a command's arguments (STARTS). then/do/else and the
    closing keywords begin a new statement, so an assignment may follow them
    on the same line. */
<INITIAL>if        STARTS(IF)
<INITIAL>then      OPENS(THEN)
<INITIAL>elif      HEAD(ELIF)
<INITIAL>else      OPENS(ELSE)
<INITIAL>fi        OPENS(FI)
<INITIAL>while     STARTS(WHILE)
<INITIAL>do        OPENS(DO)
<INITIAL>done      OPENS(DONE)
<INITIAL>fun       STARTS(FUN)
<INITIAL>cmd       STARTS(CMD)
<INITIAL>end       OPENS(END)
<INITIAL>break     STARTS(BREAK)
<INITIAL>continue  STARTS(CONTINUE)
<INITIAL>return    {
                     if (inArgs) {
                       yylval.str = new std::string(yytext, yyleng);
                       ARG(IDENTIFIER)
                     }
                     ctx.clear();
                     BEGIN(EXPR);
                     HEAD(RETURN)
                   }

<INITIAL>\|\| HEAD(CMD_OR)
<INITIAL>\|   HEAD(PIPE)
<INITIAL>&&   HEAD(CMD_AND)
<INITIAL>&    HEAD(BACKGROUND)
<INITIAL>>>   PLAIN(REDIR_APPEND)
<INITIAL>>    PLAIN(REDIR_OUT)
<INITIAL><    PLAIN(REDIR_IN)

<INITIAL,EXPR>\n  { return endLogicalLine(); }
<INITIAL,EXPR>;   { return endLogicalLine(); }

<INITIAL,EXPR>[ \t]+  { }

<EXPR>.  {
           char message[64];
           std::snprintf(message, sizeof message,
                         "invalid character '%c' in expression", yytext[0]);
           lexError(message);
         }

 /* Shell words, and the three things that look like one: the assignment
    operator, an assignment target glued to it, and a bare identifier. */
<INITIAL>{WORDCH}+ {
                     bool cmdPos = atCmdPos;
                     bool pending = assignPending;
                     atCmdPos = false;
                     assignPending = false;
                     inArgs = true;

                     if (pending && yytext[0] == '=' && yytext[1] != '=') {
                       PUSH_BACK_TO(1)
                       ctx.clear();
                       BEGIN(EXPR);
                       return ASSIGN;
                     }

                     int n = idPrefixLen(yytext);

                     if (cmdPos && n > 0 && n < yyleng
                         && yytext[n] == '=' && yytext[n + 1] != '=') {
                       PUSH_BACK_TO(n)
                       assignPending = true;
                       yylval.str = new std::string(yytext, yyleng);
                       return IDENTIFIER;
                     }

                     yylval.str = new std::string(yytext, yyleng);
                     if (n == yyleng) {
                       assignPending = cmdPos;
                       return IDENTIFIER;
                     }
                     return WORD;
                   }

 /* A file need not end with a newline, so close the last logical line. */
<INITIAL,EXPR><<EOF>> {
                        if (!emittedEofEol) {
                          emittedEofEol = true;
                          return endLogicalLine();
                        }
                        yyterminate();
                      }

%%

static int endLogicalLine()
{
   if (!ctx.empty()) {
      lexError("unclosed '(' at end of line");
      ctx.clear();
   }
   BEGIN(INITIAL);
   atCmdPos = true;
   assignPending = false;
   inArgs = false;
   return EOL;
}

static int exprKeyword(int token, bool opensStmt)
{
   assignPending = false;
   if (ctx.empty()) {
      BEGIN(INITIAL);
      atCmdPos = opensStmt;
      inArgs = false;
      return token;
   }
   atCmdPos = false;
   yylval.str = new std::string(yytext, yyleng);
   return IDENTIFIER;
}

/* Called by driver.cpp before each interactive input, after yyrestart. The
   previous input may have ended anywhere (in EXPR mode, inside parens, or
   after the end-of-file EOL), so return to the state at the start of a
   file. The line count is kept, so diagnostics number lines across the
   whole session; each input ends with a newline, so the column is 1. */
void resetLexicalContext()
{
   ctx.clear();
   BEGIN(INITIAL);
   atCmdPos = true;
   assignPending = false;
   inArgs = false;
   emittedEofEol = false;
   curColumn = 1;
}
