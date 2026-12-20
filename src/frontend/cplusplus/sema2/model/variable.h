/*
 * variable.h: [basic.pre]/6 the semantic model's variables
 * (doc/PLAN-sema2.md): "A variable is introduced by the declaration of a
 * reference other than a non-static data member or of an object."
 */
#pragma once

#include "declaration.h"
#include "expression.h"

namespace cplusplus::sema2
{

class Variable : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Variable)
    Variable(const Storage &storage, uint32_t record)
        : Declaration(storage, record)
    {
    }
    /* [dcl.pre]/9: the type its decl-specifiers and declarator describe */
    Type type() const;
    /* [dcl.init]: the value its initializer gives it; none: it is
       default-initialized ([dcl.init]/12) */
    Optional<Expression> initializer() const;
    /* [dcl.constexpr]/10: declared constexpr, so const */
    bool is_constexpr() const;
};

} // namespace cplusplus::sema2
