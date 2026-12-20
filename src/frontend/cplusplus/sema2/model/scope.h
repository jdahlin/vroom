/*
 * scope.h: [basic.scope.declarative] a declarative region and the
 * entities declared in it (doc/PLAN-sema2.md).  Only the global namespace
 * ([basic.scope.namespace]/4) so far.
 */
#pragma once

#include "declaration.h"
#include "frontend/cplusplus/owned.h"

namespace cplusplus::sema2
{

class Scope
{
  public:
    explicit Scope(const Storage &storage) : storage(storage)
    {
    }
    /* the entity declared here with this name, if one is */
    Optional<Declaration> find(Name name) const;
    /* `declared` now has a declaration here */
    void declare(Declaration declared);
    /* the entities declared here, in the order of their first
       declarations */
    uint32_t size() const
    {
        return declarations.size();
    }
    Declaration operator[](uint32_t i) const;

  private:
    const Storage &storage;
    /* (a list searched in order: a table when it matters) */
    OwnedArray<uint32_t> declarations;
};

} // namespace cplusplus::sema2
