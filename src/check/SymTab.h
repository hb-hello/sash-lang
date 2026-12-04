#ifndef SASH_SYMTAB_H
#define SASH_SYMTAB_H

#include <string>
#include <unordered_map>
#include <vector>

using namespace std;

/*
 * One lexical scope's local name table. Lookup uses a hash table; iteration
 * follows declaration order. A scope manager must search enclosing tables.
 *
 * Entries are defined and owned by the client. The table keeps non-owning
 * pointers, so an entry must outlive the table containing it. No individual
 * removal is needed: a scope and its entries are discarded together.
 */
template<class Entry>
class SymTab {
 public:
   using iterator = typename vector<Entry *>::iterator;
   using const_iterator = typename vector<Entry *>::const_iterator;

   Entry *lookup(const string &name) const {
      auto found = byName_.find(name);
      return found == byName_.end() ? nullptr : found->second;
   }

   // False means that name already has a declaration in this scope.
   bool insert(const string &name, Entry *entry) {
      auto [found, inserted] = byName_.emplace(name, entry);
      if (!inserted)
         return false;
      try {
         declarations_.push_back(entry);
      }
      catch (...) {
         byName_.erase(found);
         throw;
      }
      return true;
   }

   size_t size() const { return declarations_.size(); }
   bool empty() const { return declarations_.empty(); }

   iterator begin() { return declarations_.begin(); }
   iterator end() { return declarations_.end(); }
   const_iterator begin() const { return declarations_.begin(); }
   const_iterator end() const { return declarations_.end(); }

 private:
   unordered_map<string, Entry *> byName_;
   vector<Entry *> declarations_;
};

#endif
