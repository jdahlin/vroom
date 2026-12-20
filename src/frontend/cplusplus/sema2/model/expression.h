/*
 * expression.h: [expr] the semantic model's expressions (doc/PLAN-sema2.md).
 */
#pragma once

#include "handle.h"
#include "frontend/cplusplus/parse.h"
#include "type.h"

namespace cplusplus::sema2
{

/* [basic.lval]/1: "Every expression belongs to exactly one of the
   fundamental classifications in this taxonomy: lvalue, xvalue, or
   prvalue." */
enum class ValueCategory : uint8_t { Lvalue, Xvalue, Prvalue };

class Expression : public Handle
{
    SEMA2_HANDLE_OPTIONAL(Expression)
  public:
    Expression(const Storage &storage, uint32_t record)
        : Handle(storage, record)
    {
    }
    /* [expr.type]: the expression's type */
    Type type() const;
    /* [basic.lval]/1 */
    ValueCategory category() const;
    bool is_prvalue() const
    {
        return category() == ValueCategory::Prvalue;
    }
    /* where it is written */
    TokenIndex at() const;
};

} // namespace cplusplus::sema2
