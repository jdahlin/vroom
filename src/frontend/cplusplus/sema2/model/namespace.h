/*
 * namespace.h: [basic.namespace] the semantic model's namespaces
 * (doc/PLAN-sema2.md).  The global namespace is no Namespace: it is a
 * Scope alone ([basic.scope.namespace]/4).
 */
#pragma once

#include "declaration.h"
#include "scope.h"

namespace cplusplus::sema2
{

class Namespace : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Namespace)
    Namespace(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [namespace.def]/1: "Every namespace-definition shall appear at
       namespace scope": its body's declarative region, where every
       namespace-definition of it declares its members */
    inline Scope members() const;
    /* [namespace.def]/5: an inline namespace */
    bool is_inline() const;
    /* [namespace.std]: the namespace std */
    bool is_std() const;
    /* the next inline namespace of its enclosing namespace */
    inline Optional<Namespace> next_inline() const;
    /* [namespace.unnamed]/1 */
    bool is_unnamed() const
    {
        return name() == Name(0);
    }
};

} // namespace cplusplus::sema2
