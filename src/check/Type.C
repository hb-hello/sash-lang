#include "Type.h"

#include <algorithm>
#include <cassert>
#include <sstream>

namespace {

void collectVars(const Type *type, int level, vector<const Type *> &vars) {
  type = resolve(type);
  if (isUnbound(type)) {
    if (type->level > level && find(vars.begin(), vars.end(), type) == vars.end())
      vars.push_back(type);
    return;
  }
  for (const Type *arg : type->args)
    collectVars(arg, level, vars);
}

bool occurs(const Type *var, const Type *type) {
  assert(isUnbound(var));
  type = resolve(type);
  if (type == var)
    return true;
  for (const Type *arg : type->args)
    if (occurs(var, arg))
      return true;
  return false;
}

} // namespace

// ---------------------------------------------------------------------------
// Resolving and printing

bool isUnbound(const Type *type) {
  return type->kind == Type::VAR && type->binding == nullptr;
}

const Type *resolve(const Type *type) {
  // While type is a VAR with a binding, step to the binding; return the
  // first type that is not a bound variable.
  while (type->kind == Type::VAR && !isUnbound(type)) {
    type = type->binding;
  }
  return type;
}

bool Type::isStr() const {
  const Type *type = resolve(this);
  return type->kind == CONT && resolve(type->args[2])->kind == ZERO &&
         resolve(type->args[3])->kind == ONE;
}

bool Type::isList() const {
  const Type *type = resolve(this);
  return type->kind == CONT && resolve(type->args[2])->kind == ZERO &&
         resolve(type->args[3])->kind == ZERO;
}

bool Type::isDict() const {
  const Type *type = resolve(this);
  return type->kind == CONT && resolve(type->args[2])->kind == ONE &&
         resolve(type->args[3])->kind == ZERO;
}

string TypePrinter::varName(const Type *var) {
  for (const auto &[id, name] : names_)
    if (id == var->id)
      return name;

  const auto index = names_.size();
  string name = "'";
  name += static_cast<char>('a' + index % 26);
  if (index >= 26)
    name += to_string(index / 26);
  names_.emplace_back(var->id, name);
  return name;
}

void TypePrinter::print(ostream &out, const Type *type) {
  type = resolve(type);
  switch (type->kind) {
  case Type::VAR:
    out << varName(type);
    return;
  case Type::INT:
    out << "int";
    return;
  case Type::BOOL:
    out << "bool";
    return;
  case Type::VOID:
    out << "void";
    return;
  case Type::ZERO:
    out << '0';
    return;
  case Type::ONE:
    out << '1';
    return;
  case Type::CONT:
    if (type->isStr()) {
      out << "String";
    } else if (type->isDict()) {
      out << "Dict(";
      print(out, type->args[0]);
      out << ", ";
      print(out, type->args[1]);
      out << ')';
    } else if (type->isList()) {
      out << "List(";
      print(out, type->args[1]);
      out << ')';
    } else {
      out << "cont(";
      for (size_t i = 0; i < type->args.size(); ++i) {
        if (i != 0)
          out << ", ";
        print(out, type->args[i]);
      }
      out << ')';
    }
    return;
  case Type::TUPLE:
    out << '(';
    print(out, type->args[0]);
    out << ", ";
    print(out, type->args[1]);
    out << ')';
    return;
  case Type::FUN:
    if (type->arity() == 0)
      out << "()";
    for (unsigned i = 0; i < type->arity(); ++i) {
      if (i != 0)
        out << " * ";
      const Type *param = resolve(type->param(i));
      if (param->isFun())
        out << '(';
      print(out, param);
      if (param->isFun())
        out << ')';
    }
    out << " -> ";
    print(out, type->result());
    return;
  }
}

void printType(ostream &out, const Type *type) {
  TypePrinter printer;
  printer.print(out, type);
}

string typeString(const Type *type) {
  ostringstream out;
  printType(out, type);
  return out.str();
}

pair<string, string> typeStrings(const Type *first, const Type *second) {
  TypePrinter printer;
  ostringstream firstOut, secondOut;
  printer.print(firstOut, first);
  printer.print(secondOut, second);
  return {firstOut.str(), secondOut.str()};
}

// ---------------------------------------------------------------------------
// Construction

TypeStore::TypeStore(UndoLog &undo) : undo_(undo) {
  // Permanent store-owned constants: construction must not add undo actions
  // targeting a partially constructed store, or commit another user's work.
  auto constant = [this](Type::Kind kind) {
    auto owned = unique_ptr<Type>(new Type(kind));
    const Type *result = owned.get();
    types_.push_back(move(owned));
    return result;
  };
  int_ = constant(Type::INT);
  bool_ = constant(Type::BOOL);
  void_ = constant(Type::VOID);
  zero_ = constant(Type::ZERO);
  one_ = constant(Type::ONE);
}

const Type *TypeStore::make(Type::Kind kind, vector<const Type *> args, int id,
                            int lvl) {
  // Create a Type of this kind and arguments with `new` (Type's constructor
  // is private, and make_unique is not a friend), wrap it in a unique_ptr
  // at once, push that onto types_, and return the raw pointer. id and
  // level default to 0; freshVar supplies them for variables.

  auto type = unique_ptr<Type>(new Type(kind, move(args), id, lvl));
  const Type *result = type.get();
  undo_.append(types_, move(type));
  return result;
}

const Type *TypeStore::freshVar() {
  // Create an unbound VAR through make(), with the next id (for
  // printing) and level level_ (the current definition depth, for
  // generalize).
  const int id = nextVarId_;
  undo_.assign(nextVarId_, id + 1);
  return make(Type::VAR, {}, id, level_);
}

const Type *TypeStore::cont(const Type *k, const Type *v, const Type *d,
                            const Type *s) {
  // make(CONT, {k, v, d, s}).
  return make(Type::CONT, {k, v, d, s});
}

const Type *TypeStore::stringType() {
  // keyed by int position, holding ints
  return cont(int_, int_, zero_, one_);
}

const Type *TypeStore::listOf(const Type *elem) {
  return cont(int_, elem, zero_, zero_);
}

const Type *TypeStore::dictOf(const Type *key, const Type *value) {
  return cont(key, value, one_, zero_);
}

const Type *TypeStore::tupleOf(const Type *first, const Type *second) {
  return make(Type::TUPLE, {first, second});
}

const Type *TypeStore::funOf(vector<const Type *> params, const Type *result) {
  // Append result to params
  params.push_back(move(result));
  return make(Type::FUN, params);
}

// ---------------------------------------------------------------------------
// Unification

void TypeStore::lowerLevels(const Type *type, int level) {
  type = resolve(type);
  if (isUnbound(type)) {
    if (type->level > level)
      undo_.assign(type->level, level);
    return;
  }
  for (const Type *arg : type->args)
    lowerLevels(arg, level);
}

bool TypeStore::unify(const Type *a, const Type *b) {
  // 1. Resolve both. If they are the same pointer, they are already equal:
  //    true.
  // 2. If either is an unbound VAR (swap so it is a):
  //    - occurs check: if a occurs anywhere inside b, binding would make an
  //      infinite type ('a = List('a)): false. Needs a small recursive
  //      helper over resolved arguments.
  //    - lowerLevels(b, a->level), so b's variables are no deeper than the
  //      variable they are being bound to.
  //    - a->binding = b; true.
  // 3. Otherwise both are constructors: false unless they have the same
  //    kind and the same number of arguments; then unify the arguments
  //    pairwise, stopping at the first that fails.
  // Changes remain until the enclosing transaction rolls back (see Type.h).

  a = resolve(a);
  b = resolve(b);
  if (a == b)
    return true;
  if (!isUnbound(a) && isUnbound(b))
    swap(a, b);

  if (isUnbound(a)) {
    if (occurs(a, b))
      return false;
    if (isUnbound(b)) {
      // a will resolve to b, so b takes on a's constraints.
      for (Type::Kind kind : a->forbiddenKinds)
        undo_.insert(b->forbiddenKinds, kind);
    } else if (a->forbiddenKinds.count(b->kind)) {
      return false;
    }
    lowerLevels(b, a->level);
    undo_.assign(a->binding, b);
    return true;
  }

  if (a->kind != b->kind || a->args.size() != b->args.size())
    return false;
  for (size_t i = 0; i < a->args.size(); ++i)
    if (!unify(a->args[i], b->args[i]))
      return false;
  return true;
}

bool TypeStore::forbidKind(const Type *type, Type::Kind kind) {
  assert(kind != Type::VAR);
  type = resolve(type);
  if (!isUnbound(type))
    return type->kind != kind;
  undo_.insert(type->forbiddenKinds, kind);
  return true;
}

// ---------------------------------------------------------------------------
// Schemes

const Type *TypeStore::copy(
    const Type *type,
    const vector<pair<const Type *, const Type *>> &subst) {
  // Resolve type, then:
  //   VAR          its replacement in subst if it has one, else itself
  //                (a variable that is not quantified is shared)
  //   no args      itself (the constants, and nothing to replace inside)
  //   otherwise    copy each argument; if none changed, return type itself,
  //                else make() a new node of the same kind with the copies
  // Unchanged subtrees are shared rather than duplicated.
  type = resolve(type);
  if (isUnbound(type)) {
    for (const auto &[var, replacement] : subst)
      if (type == var)
        return replacement;
    return type;
  }
  if (type->args.empty())
    return type;

  vector<const Type *> args;
  args.reserve(type->args.size());
  bool changed = false;
  for (const Type *arg : type->args) {
    const Type *copied = copy(arg, subst);
    args.push_back(copied);
    changed |= copied != arg;
  }
  return changed ? make(type->kind, move(args)) : type;
}

const Type *TypeStore::instantiate(const Scheme &scheme) {
  // With no quantified variables, return scheme.type() itself. Otherwise
  // pair each quantified variable with a freshVar() (at the current level)
  // and return copy(scheme.type(), those pairs).
  if (scheme.vars_.empty())
    return scheme.type();
  vector<pair<const Type *, const Type *>> subst;
  subst.reserve(scheme.vars_.size());
  for (const Type *var : scheme.vars_) {
    // Each fresh copy keeps the constraints of the variable it replaces.
    const Type *fresh = freshVar();
    for (Type::Kind kind : var->forbiddenKinds)
      forbidKind(fresh, kind);
    subst.emplace_back(var, fresh);
  }
  return copy(scheme.type(), subst);
}

Scheme TypeStore::generalize(const Type *type) const {
  // Walk the resolved type and collect, once each, every unbound VAR whose
  // level is greater than level_: created inside the definition just
  // finished and not bound into anything outside it. Return
  // Scheme(type, those variables). Called after the definition's
  // LevelGuard is gone, so level_ is the enclosing level.
  vector<const Type *> vars;
  collectVars(type, level_, vars);
  return Scheme(type, move(vars));
}

Scheme TypeStore::generalizeAll(const Type *type) const {
  // Like generalize, but collect every unbound VAR whatever its level: a
  // built-in's type mentions only variables of its own. The collecting
  // walk can be shared with generalize, taking the level to compare
  // against (-1 here, so every level is deeper).
  vector<const Type *> vars;
  collectVars(type, -1, vars);
  return Scheme(type, move(vars));
}
