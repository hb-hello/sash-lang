#include "Ast.h"
#include "parser.hpp"

#include <cctype>
#include <cstdio>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <unistd.h>

using namespace std;

extern FILE *yyin;
extern CompoundStmt *parseTree;
extern YYLTYPE yylloc;
extern void yyrestart(FILE *input);
extern void resetLexicalContext();
extern void checkProgram(CompoundStmt *program);
extern int evaluateProgram(CompoundStmt *program);
static int parseErrors = 0;

void yyerror(const char *message)
{
   ++parseErrors;
   fprintf(stderr, "%d:%d: %s\n",
           yylloc.first_line, yylloc.first_column, message);
}

static int run(CompoundStmt *program)
{
   try {
      checkProgram(program);
      return evaluateProgram(program);
   }
   catch (const exception &problem) {
      cerr << problem.what() << '\n';
      return 1;
   }
}

static int script(FILE *input)
{
   yyin = input;
   parseErrors = 0;
   int result = yyparse();
   unique_ptr<CompoundStmt> program(parseTree);
   parseTree = nullptr;
   if (result != 0 || parseErrors != 0) return 1;
   return run(program.get());
}

static string firstWord(const string &line)
{
   size_t i = 0;
   while (i < line.size() && isspace((unsigned char)line[i])) ++i;
   size_t start = i;
   while (i < line.size() &&
          (isalnum((unsigned char)line[i]) || line[i] == '_')) ++i;
   return line.substr(start, i - start);
}

class InputUnit {
   string text_;
   vector<string> blocks_;
   int delimiters_ = 0;
   bool continued_ = false;

   void scanStatement(const string &line, size_t begin, size_t end)
   {
      string word = firstWord(line.substr(begin, end - begin));
      if (word == "if" || word == "while" ||
          word == "fun" || word == "cmd")
         blocks_.push_back(word);
      else if (word == "fi" || word == "done" || word == "end") {
         if (!blocks_.empty()) blocks_.pop_back();
      }
   }

 public:
   void add(const string &line)
   {
      bool quoted = false;
      bool escaped = false;
      bool atStatementStart = delimiters_ == 0 && !continued_;
      size_t begin = 0;
      size_t end = line.size();
      for (size_t i = 0; i < line.size(); ++i) {
         char ch = line[i];
         if (escaped) { escaped = false; continue; }
         if (ch == '\\') { escaped = true; continue; }
         if (ch == '"') { quoted = !quoted; continue; }
         if (quoted) continue;
         if (ch == '#' &&
             (i == 0 || isspace((unsigned char)line[i - 1]) ||
              string(";|&()<>").find(line[i - 1]) != string::npos)) {
            end = i;
            break;
         }
         if (ch == '(' || ch == '[' || ch == '{') ++delimiters_;
         if (ch == ')' || ch == ']' || ch == '}') --delimiters_;
         if (ch == ';' && delimiters_ == 0) {
            if (atStatementStart) scanStatement(line, begin, i);
            begin = i + 1;
            atStatementStart = true;
         }
      }
      if (atStatementStart) scanStatement(line, begin, end);
      continued_ = escaped;
      text_ += line;
      text_ += '\n';
   }

   bool complete() const
   {
      return blocks_.empty() && delimiters_ <= 0 && !continued_;
   }

   bool empty() const { return text_.empty(); }
   const string &text() const { return text_; }
   void clear() { *this = InputUnit(); }
};

static int interactive()
{
   vector<unique_ptr<CompoundStmt>> programs;
   InputUnit unit;
   string line;
   int status = 0;
   bool prompt = isatty(STDIN_FILENO);
   while (true) {
      if (prompt)
         cout << (unit.empty() ? "sash> " : "...> ") << flush;
      if (!getline(cin, line)) break;
      unit.add(line);
      if (!unit.complete()) continue;

      FILE *input = fmemopen((void *)unit.text().data(),
                             unit.text().size(), "r");
      if (input == nullptr) { perror("fmemopen"); return 2; }
      yyrestart(input);
      resetLexicalContext();
      parseErrors = 0;
      int result = yyparse();
      fclose(input);
      programs.emplace_back(parseTree);
      parseTree = nullptr;
      if (result != 0 || parseErrors != 0) status = 1;
      else status = run(programs.back().get());
      unit.clear();
   }
   if (!unit.empty()) {
      cerr << "incomplete interactive input\n";
      return 1;
   }
   return status;
}

int main(int argc, char **argv)
{
   if (argc > 2) {
      fprintf(stderr, "usage: %s [-i | FILE]\n", argv[0]);
      return 2;
   }
   if (argc == 2 && string(argv[1]) == "-i")
      return interactive();
   if (argc == 1 && isatty(STDIN_FILENO))
      return interactive();
   if (argc == 2) {
      FILE *input = fopen(argv[1], "rb");
      if (input == nullptr) { perror(argv[1]); return 2; }
      int status = script(input);
      fclose(input);
      return status;
   }
   return script(stdin);
}
