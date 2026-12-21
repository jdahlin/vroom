/*
 * statement.h: [stmt] the semantic model's statements (doc/PLAN-sema2.md).
 */
#pragma once

#include "expression.h"
#include "variable.h"
#include "frontend/cplusplus/optional.h"
#include "iterator.h"

namespace cplusplus::sema2
{

/* [stmt.pre]/1: the kinds of statement the model has so far */
enum class StatementKind : uint8_t {
    Compound, /* [stmt.block] */
    Return,   /* [stmt.return] */
    /* [stmt.dcl]: a declaration-statement of variables (its other
       declarations are in the block scope alone) */
    Declaration,
    /* [stmt.expr]: an expression statement, or a null statement (no
       operand) */
    Expression,
    /* [stmt.if]: an init-statement, a condition contextually converted to
       bool, the substatement, and the one after else */
    If,
    /* [stmt.while], [stmt.do], [stmt.for]: a condition (none: a for
       without one), the body, and of a for its init-statement and
       increment expression */
    While,
    Do,
    For,
    /* [stmt.switch]: an init-statement, the promoted condition and the
       body, which holds its Case statements */
    Switch,
    /* [stmt.label]: case constant-expression : statement, or default :
       statement */
    Case,
    /* [dcl.attr.fallthrough]: a null statement of the attribute
       fallthrough, which directly precedes a case label */
    Fallthrough,
    Break,    /* [stmt.break] */
    Continue, /* [stmt.cont] */
};

class Statement : public Handle<StatementIndex>
{
    SEMA2_HANDLE_OPTIONAL(Statement)
    Statement(const Storage &storage, StatementIndex record)
        : Handle<StatementIndex>(storage, record)
    {
    }
    StatementKind kind() const;
    /* where it was written */
    Location where() const;
    /* [stmt.return]/2: a return statement's operand, if it has one; an
       expression statement's expression */
    Optional<Expression> operand() const;
    /* [stmt.block]/1: a compound statement's statements, in order */
    class Statements;
    Statements statements() const;
    /* [stmt.dcl]: the variables a declaration statement declares */
    class Variables;
    Variables variables() const;
    /* [stmt.if]: its init-statement, condition (a bool prvalue), first
       substatement and the else one */
    /* (also a For's or a Switch's init-statement) */
    Optional<Statement> init_statement() const;
    Expression condition() const;
    /* a While's, Do's, For's or Switch's condition (none: a for without
       one), body and a For's increment */
    Optional<Expression> loop_condition() const;
    Statement body() const;
    Optional<Expression> increment() const;
    /* a Case's value (the switch condition's type's, as its bits), none
       of default, and the statement it labels */
    Optional<uint64_t> case_value() const;
    Statement labeled() const;
    Statement then_statement() const;
    Optional<Statement> else_statement() const;

  private:
    uint32_t statement_count() const;
    uint32_t variable_count() const;
    Statement statement(uint32_t i) const;
    Variable variable(uint32_t i) const;
};

/* a declaration statement's variables, for a range-for */
class Statement::Variables
{
  public:
    class Iterator : public BidirectionalIterator<Iterator, Variable>
    {
      public:
        Iterator() = default;
        Iterator(Statement declaration, uint32_t at)
            : declaration(declaration), at(at)
        {
        }
        Variable operator*() const
        {
            return declaration->variable(at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        Iterator &operator--()
        {
            at--;
            return *this;
        }
        /* (iterators of one range: the same declaration) */
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.at == b.at;
        }

      private:
        Optional<Statement> declaration;
        uint32_t at = 0;
    };
    explicit Variables(Statement declaration) : declaration(declaration)
    {
    }
    Iterator begin() const
    {
        return {declaration, 0};
    }
    Iterator end() const
    {
        return {declaration, declaration.variable_count()};
    }
    [[nodiscard]] uint32_t size() const
    {
        return declaration.variable_count();
    }
    [[nodiscard]] bool empty() const
    {
        return size() == 0;
    }

  private:
    Statement declaration;
};

/* a compound statement's statements, for a range-for */
class Statement::Statements
{
  public:
    class Iterator : public BidirectionalIterator<Iterator, Statement>
    {
      public:
        Iterator() = default;
        Iterator(Statement compound, uint32_t at) : compound(compound), at(at)
        {
        }
        Statement operator*() const
        {
            return compound->statement(at);
        }
        Iterator &operator++()
        {
            at++;
            return *this;
        }
        Iterator &operator--()
        {
            at--;
            return *this;
        }
        /* (iterators of one range: the same compound) */
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.at == b.at;
        }

      private:
        Optional<Statement> compound;
        uint32_t at = 0;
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
    [[nodiscard]] uint32_t size() const
    {
        return compound.statement_count();
    }
    [[nodiscard]] bool empty() const
    {
        return size() == 0;
    }

  private:
    Statement compound;
};

inline Statement::Statements Statement::statements() const
{
    return Statements(*this);
}

inline Statement::Variables Statement::variables() const
{
    return Variables(*this);
}

/* [stmt.switch]/2: the case and default labels of a switch's body, in
   order, to `visit` (each in the body or in a block of it: one in a
   nested statement other than a block is not analysed yet, and a nested
   switch has its own) */
template <class Visit> void each_case(Statement s, Visit &visit)
{
    switch (s.kind()) {
    case StatementKind::Case:
        visit(s);
        each_case(s.labeled(), visit);
        return;
    case StatementKind::Compound:
        for (Statement inner : s.statements())
            each_case(inner, visit);
        return;
    default:
        return;
    }
}

} // namespace cplusplus::sema2
