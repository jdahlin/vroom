/*
 * scope.h: [basic.scope.declarative] a declarative region and the entities
 * declared in it (doc/PLAN-sema2.md): a namespace's
 * ([basic.scope.namespace]), the global namespace's among them.
 */
#pragma once

#include "declaration.h"

namespace cplusplus::sema2
{

class Namespace;

class Scope : public Handle
{
    SEMA2_HANDLE_OPTIONAL(Scope)
    Scope(const Storage &storage, uint32_t record) : Handle(storage, record)
    {
    }
    /* [basic.scope.namespace]/4: the outermost declarative region, the
       global namespace's */
    bool is_global() const;
    /* [temp.local]/6: the region of a template-declaration's parameters
       (owned by no entity) */
    bool is_template_parameters() const;
    /* the scope it is in; none for the global namespace */
    Optional<Scope> enclosing() const;
    /* the namespace or class whose region it is; none for the global
       namespace */
    Optional<Declaration> owner() const;
    /* [basic.scope.declarative]/4: the entity declared here with this
       name, if one is (a list searched in order: a table when it
       matters) */
    Optional<Declaration> find(Name name) const;

    /* [basic.scope.namespace]/1: its members, in the order of their first
       declarations: for (Declaration d : scope) */
    class Members
    {
      public:
        Declaration operator*() const;
        Members &operator++();
        friend bool operator==(const Members &a, const Members &b)
        {
            return a.at == b.at;
        }

      private:
        friend class Scope;
        Members(const Storage *home, Optional<uint32_t> at) : home(home), at(at)
        {
        }
        const Storage *home;
        Optional<uint32_t> at;
    };
    Members begin() const;
    Members end() const;
};

} // namespace cplusplus::sema2
