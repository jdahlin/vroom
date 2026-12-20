/*
 * expression.h: [expr] the semantic model's expressions (doc/PLAN-sema2.md).
 */
#pragma once

#include "handle.h"
#include "location.h"
#include "type.h"

namespace cplusplus::sema2
{

/* [basic.lval]/1: "Every expression belongs to exactly one of the
   fundamental classifications in this taxonomy: lvalue, xvalue, or
   prvalue." */
enum class ValueCategory : uint8_t { Lvalue, Xvalue, Prvalue };

/* the expressions the model has, by their form */
enum class ExpressionKind : uint8_t {
    Literal,        /* [expr.prim.literal] */
    Name,           /* [expr.prim.id.unqual]: an id-expression naming a
                       variable, an lvalue */
    LvalueToRvalue, /* [conv.lval]: a glvalue's value, a prvalue */
};

class Expression : public Handle
{
    SEMA2_HANDLE_OPTIONAL(Expression)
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
    ExpressionKind kind() const;
    /* where it was written */
    Location where() const;
    /* [expr.prim.literal]: an integer literal's value */
    uint64_t value() const;
    /* [expr.prim.id.unqual]/2: the variable a Name designates */
    Declaration named() const;
    /* [conv.lval]: the glvalue an LvalueToRvalue converts */
    Expression operand() const;
};

} // namespace cplusplus::sema2
