#ifndef SASH_BINDING_H
#define SASH_BINDING_H

#include <memory>
#include <string>
#include <vector>

using namespace std;

class DefStmt;

/*
 * What one name in the program refers to, as the evaluator needs it: no
 * types, no scopes, nothing about how the name was checked.
 *
 * The checker makes one Binding for each symbol it declares (each SymInfo
 * points to its own) and links every AST node that declares or uses a name
 * to the Binding the name resolved to. The evaluator then follows those
 * links and never looks a name up: which variable, function or command a
 * node means was settled once, while checking.
 *
 * A Binding never changes after it is made. Redefining a fun or cmd makes a
 * new Binding for the new definition; nodes checked before still point to
 * the old one, so they run the old body, as they were checked.
 *
 * At run time a Binding is also the key of a variable's value: the frame it
 * lives in is chosen by owner (see below).
 */
class BindingStore;

class Binding {
 public:
   enum Kind {
      VARIABLE,   // a variable, parameter or argv
      FUNCTION,   // a fun
      COMMAND,    // a cmd
      BUILTIN,    // a built-in function
   };

   const Kind kind;

   // The name as written, for debugging output only: the evaluator never
   // looks anything up by it, except a BUILTIN's implementation (below).
   const string name;

   // The FUNCTION or COMMAND whose body declares this name, or nullptr for
   // one declared at top level (in GLOBAL, or a block or loop there) and
   // for built-ins. For a VARIABLE this picks its frame: nullptr is the one
   // global frame, anything else the frame of the current call of owner.
   const Binding *const owner;

   // FUNCTION or COMMAND: the definition, whose parameters to bind and body
   // to run on a call. nullptr for every other kind.
   const DefStmt *const def;

   Binding(const Binding &) = delete;
   Binding &operator=(const Binding &) = delete;

 private:
   // Only BindingStore makes bindings, and it owns every one it makes.
   friend class BindingStore;
   Binding(Kind k, string n, const Binding *o, const DefStmt *d)
      : kind(k), name(move(n)), owner(o), def(d) {}
};

// A BUILTIN has no definition in the program. The evaluator picks its C++
// implementation by name, once per call site or once per binding; the
// checker has already made sure the name is one of the built-ins.

// Makes and owns every Binding, in order of creation, as TypeStore and
// SymbolStore do for types and symbols. Neither phase owns it: the checker
// fills it, the evaluator reads it, and it lives as long as the process.
class BindingStore {
 private:
   vector<unique_ptr<Binding>> bindings_;

 public:
   BindingStore() = default;
   BindingStore(const BindingStore &) = delete;
   BindingStore &operator=(const BindingStore &) = delete;

   // A new Binding, owned by this store. def is required for FUNCTION and
   // COMMAND and must be nullptr otherwise.
   const Binding *make(Binding::Kind kind, string name,
                       const Binding *owner, const DefStmt *def = nullptr);

   const vector<unique_ptr<Binding>> &all() const { return bindings_; }
};

// The store every binding in this process lives in: created on first use
// and kept until the process exits, so bindings of earlier interactive
// inputs stay valid while later ones run.
BindingStore &bindings();

#endif
