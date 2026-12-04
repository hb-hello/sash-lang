#ifndef PROGRAM_ELEM_H
#define PROGRAM_ELEM_H

#include <ostream>
#include <string>

using namespace std;

// One-based source position; the file name may be empty.
struct SrcLoc {
   string file;
   int line;
   int column;

   SrcLoc(string f = "", int l = 0, int c = 0)
      : file(f), line(l), column(c) {}
};

class ProgramElem {
 private:
   SrcLoc loc_;

 public:
   explicit ProgramElem(const SrcLoc &loc) : loc_(loc) {}
   ProgramElem(const ProgramElem &) = delete;
   ProgramElem &operator=(const ProgramElem &) = delete;
   virtual ~ProgramElem() = default;

   const SrcLoc &loc() const { return loc_; }
   int line() const { return loc_.line; }
   int column() const { return loc_.column; }
   const string &file() const { return loc_.file; }

   virtual void print(ostream &out, int indent = 0) const = 0;
};

inline ostream &operator<<(ostream &out, const ProgramElem &elem)
{
   elem.print(out);
   return out;
}

#endif
