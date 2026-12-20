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
    /* [stmt.dcl]: a declaration-statement of variables (its other
       declarations are in the block scope alone) */
    Declaration,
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
    class Statements;
    Statements statements() const;

  private:
    uint32_t statement_count() const;
    Statement statement(uint32_t i) const;
};

/* a compound statement's statements, for a range-for */
class Statement::Statements
{
  public:
    class Iterator
    {
      public:
        Iterator(Statement compound, uint32_t at) : compound(compound), at(at)
        {
        }
        Statement operator*() const
        {
            return compound.statement(at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.at == b.at;
        }

      private:
        Statement compound;
        uint32_t at;
    };
    explicit Statements(Statement compound) : compound(compound)
    {
    }
    Iterator begin() const
    {
        return {compound, 0};
    }
    Iterator end() const
    {
        return {compound, compound.statement_count()};
    }

  private:
    Statement compound;
};

inline Statement::Statements Statement::statements() const
{
    return Statements(*this);
}

} // namespace cplusplus::sema2
