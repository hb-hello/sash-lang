#ifndef SASH_SYMBOL_H
#define SASH_SYMBOL_H

#include "ProgramElem.h"
#include "Type.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace std;

/*
 * What is known about each declared name, and the store that owns it.
 *
 * Symbols outlive the scopes they were declared in: scopes exist only while
 * checking (Scope.h), but a symbol lives as long as its SymbolStore, so
 * whatever refers to it later (the AST, the evaluator, a debugging dump)
 * can rely on it.
 */

/*
 * One declared name. Variables, functions and defined commands share one
 * namespace, so lookup returns a SymInfo and each use tests for the kind it
 * needs with dynamic_cast: a command head finds only a CmdInfo, a bare
 * command argument only a VarInfo, and in an expression a FunInfo may only
 * be applied and a CmdInfo not at all.
 *
 * Symbols are plain data, owned by a SymbolStore and referred to by
 * pointer, so they are never copied. Only a SymbolStore creates them: every
 * constructor is private, with SymbolStore as a friend, except SymInfo's
 * and FunInfo's, which are protected so subclasses can use them. A subclass
 * that inherits its constructor (BuiltinInfo and those in Builtins.C) needs
 * no friend declaration of its own.
 */
class Binding;
class SymbolStore;

struct SymInfo {
   string name;
   SrcLoc loc;

   // The fun or cmd (a FunInfo or CmdInfo) whose body declares this name,
   // or nullptr at top level and for built-ins. Set when it is declared.
   const SymInfo *owner = nullptr;

   // What this name currently refers to at run time (Binding.h), set by the
   // checker right after declaring it. A redefinition of a fun or cmd points
   // this at a new Binding; nodes checked before keep the old one.
   const Binding *binding = nullptr;

   SymInfo(const SymInfo &) = delete;
   SymInfo &operator=(const SymInfo &) = delete;
   virtual ~SymInfo() = default;

 protected:
   friend class SymbolStore;
   SymInfo(string n, const SrcLoc &l) : name(move(n)), loc(l) {}
};

// A variable or parameter. Its type is monomorphic: every use shares it,
// because a container held in a variable can be changed in place.
struct VarInfo : SymInfo {
   const Type *type;
   bool readOnly;                       // cannot be assigned (argv)

 private:
   friend class SymbolStore;
   VarInfo(string n, const SrcLoc &l, const Type *t, bool ro = false)
      : SymInfo(move(n), l), type(t), readOnly(ro) {}
};

// A function. For a fun, the scheme is monomorphic while its own body is
// being checked, so recursive calls share one type, and generalized once
// the body is done; every call instantiates it.
//
// The built-ins are symbols of a subclass, BuiltinInfo (Builtins.h), which
// adds the checks some of them need for their calls. Nothing here depends
// on those checks.
struct FunInfo : SymInfo {
   Scheme scheme;

 protected:
   friend class SymbolStore;
   FunInfo(string n, const SrcLoc &l, Scheme s)
      : SymInfo(move(n), l), scheme(move(s)) {}
};

// A defined command: String * ... * String -> int, one String per named
// parameter. Its type is never polymorphic.
struct CmdInfo : SymInfo {
   const Type *type;

 private:
   friend class SymbolStore;
   CmdInfo(string n, const SrcLoc &l, const Type *t)
      : SymInfo(move(n), l), type(t) {}
};

// "variable", "function" or "command", for messages and printing.
inline const char *kindName(const SymInfo &sym)
{
   if (dynamic_cast<const VarInfo *>(&sym) != nullptr)
      return "variable";
   if (dynamic_cast<const FunInfo *>(&sym) != nullptr)
      return "function";
   return "command";
}

// Creates and owns every symbol, in order of creation, the way TypeStore
// does every type. It knows nothing about names or scopes:
// TypeContext::declare creates symbols here and makes them visible in the
// current scope.
class SymbolStore {
 private:
   vector<unique_ptr<SymInfo>> symbols_;

 public:
   SymbolStore() = default;
   SymbolStore(const SymbolStore &) = delete;
   SymbolStore &operator=(const SymbolStore &) = delete;

   // A new Sym built from args, owned by this store. (make_unique is not a
   // friend of the symbols, so it cannot call their constructors.)
   template<class Sym, class... Args>
   Sym *make(Args &&...args) {
      unique_ptr<Sym> owned(new Sym(forward<Args>(args)...));
      Sym *sym = owned.get();
      symbols_.push_back(move(owned));
      return sym;
   }

   const vector<unique_ptr<SymInfo>> &all() const { return symbols_; }
};

#endif
