/*
 * statement.h: [stmt] the semantic model's statements (doc/PLAN-sema2.md).
 */
#pragma once

#include "expression.h"
#include "frontend/cplusplus/optional.h"

namespace cplusplus::sema2
{

/* [stmt.pre]/1: the kinds of statement the model has so far */
enum class StatementKind : uint8_t {
    Compound, /* [stmt.block] */
    Return,   /* [stmt.return] */
};

class Statement : public Handle
{
    SEMA2_HANDLE_OPTIONAL(Statement)
    Statement(const Storage &storage, uint32_t record) : Handle(storage, record)
    {
    }
    StatementKind kind() const;
    /* where it was written */
    Location where() const;
    /* [stmt.return]/2: a return statement's operand, if it has one */
    Optional<Expression> operand() const;
    /* [stmt.block]/1: a compound statement's statements, in order */
    uint32_t statement_count() const;
    Statement statement(uint32_t i) const;
};

} // namespace cplusplus::sema2
