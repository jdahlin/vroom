/*
 * statement.h: [stmt] the semantic model's statements (doc/PLAN-sema2.md).
 */
#pragma once

#include "assembly.h"
#include "expression.h"
#include "label.h"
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
    /* [stmt.label]: case constant-expression : statement (GNU: a range of
       them), or default : statement */
    Case,
    /* [stmt.label]: identifier : statement */
    Label,
    /* [ext:gnu_local_labels] __label__ of one label, before the next's or
       a null statement */
    LocalLabel,
    /* [stmt.goto]; [ext:gnu_labels_as_values]: goto * expression */
    Goto,
    ComputedGoto,
    /* [ext:clang_later_edition_features]: [[assume(E)]]; its operand() E, converted to bool and
       without side effects */
    Assume,
    /* [ext:gnu_asm_statements]: asm ( ... ) ; its assembly() */
    Assembly,
    /* [dcl.attr.fallthrough]: a null statement of the attribute
       fallthrough, which directly precedes a case label */
    Fallthrough,
    Break,    /* [stmt.break] */
    Continue, /* [stmt.cont] */
    /* [dcl.pre]/6, [temp.res]/8: a static_assert-declaration whose
       condition is value-dependent, evaluated at each instantiation */
    StaticAssert,
    /* [except.pre]: a try-block, its body and its Handler statements (a
       function's body: a function-try-block); a handler, of a type or of
       every exception */
    Try,
    Handler,
    /* [stmt.ranged]: a template's, whose for-range-initializer is
       type-dependent; another is the For it "is equivalent to" */
    RangeFor,
};

/* [dcl.attr.likelihood]: whether an if's condition is expected to hold, as
   the attribute of one of its substatements says */
enum class Likelihood : uint8_t { Unknown, Likely, Unlikely };

class StatementNode;

class Statement : public Handle<StatementIndex>
{
    SEMA2_HANDLE_OPTIONAL(Statement)
    Statement(const Storage &storage, StatementIndex record)
        : Handle<StatementIndex>(storage, record)
    {
    }
    /* a node `new (context)` just made (context/statement-nodes.h),
       appended to the table */
    Statement(const StatementNode *made);
    StatementKind kind() const;
    /* where it was written */
    Location where() const;
    /* a compound statement's closing brace (where(), of one not written) */
    Location block_end() const;
    /* [stmt.return]/2: a return statement's operand, if it has one; an
       expression statement's expression; a computed goto's */
    Optional<Expression> operand() const;
    /* [ext:clang_musttail]: a return statement whose call is a jump */
    bool is_musttail() const;
    /* [stmt.if]: its init-statement, condition (a bool prvalue), first
       substatement and the else one */
    /* (also a For's or a Switch's init-statement) */
    Optional<Statement> init_statement() const;
    Expression condition() const;
    Likelihood likelihood() const;
    /* a StaticAssert's condition and its declaration's syntax node */
    Expression assertion() const;
    uint32_t assertion_written() const;
    /* a While's, Do's, For's or Switch's condition (none: a for without
       one), body (a RangeFor's, Try's and Handler's too) and a For's
       increment */
    Optional<Expression> loop_condition() const;
    Statement body() const;
    Optional<Expression> increment() const;
    /* [stmt.while]/2: the declaration of a While's or For's condition,
       made and destroyed by each iteration */
    Optional<Statement> condition_declaration() const;
    /* a Case's value (the switch condition's type's, as its bits), none
       of default (or of a dependent one), the last value of a GNU case
       range, the two as expressions, and the statement it labels (a
       Label's or LocalLabel's too) */
    bool is_default() const;
    Optional<ConstantValue> case_value() const;
    Optional<ConstantValue> case_last() const;
    Optional<Expression> case_expression() const;
    Optional<Expression> case_last_expression() const;
    Statement labeled() const;
    /* the label of a Label, a LocalLabel or a Goto */
    sema2::Label label() const;
    sema2::Assembly assembly() const;
    /* a RangeFor's for-range-initializer, the variable its
       for-range-declaration declares and the type it declares it with */
    Expression range() const;
    Variable range_variable() const;
    bool range_awaits() const;
    Type range_declared_type() const;
    Statement then_statement() const;
    Optional<Statement> else_statement() const;
    bool is_constexpr_if() const;
    /* [ext:clang_later_edition_features]: if consteval */
    bool is_consteval_if() const;
    /* [except.handle]: a Handler's type, adjusted, without its reference
       and top-level cv ([except.handle]/3; none: catch (...)), and the
       variable its exception-declaration declares */
    Optional<Type> caught_type() const;
    Optional<Variable> caught_variable() const;

  private:
    uint32_t statement_count() const;
    uint32_t variable_count() const;
    uint32_t handler_count() const;
    Statement handler(uint32_t i) const;
    Statement statement(uint32_t i) const;
    Variable variable(uint32_t i) const;

  public:
    /* [stmt.block]/1: a compound statement's statements, in order */
    using Statements = Positions<Statement, Statement, &Statement::statement,
                                 &Statement::statement_count>;
    Statements statements() const
    {
        return Statements(*this);
    }
    /* [except.pre]/1: a Try's handlers, in order */
    using Handlers = Positions<Statement, Statement, &Statement::handler,
                               &Statement::handler_count>;
    Handlers handlers() const
    {
        return Handlers(*this);
    }
    /* [stmt.dcl]: the variables a declaration statement declares */
    using Variables = Positions<Statement, Variable, &Statement::variable,
                                &Statement::variable_count>;
    Variables variables() const
    {
        return Variables(*this);
    }
    /* ... and the class or enumeration its specifiers declare */
    Optional<Declaration> declared_type() const;
};

/* the statements directly in `s`, in the order their code is made in, to
   `visit` (none of an expression's) */
template <class Visit> void each_substatement(Statement s, Visit &visit)
{
    switch (s.kind()) {
    case StatementKind::Compound:
        for (Statement inner : s.statements())
            visit(inner);
        return;
    case StatementKind::Case:
    case StatementKind::Label:
    case StatementKind::LocalLabel:
        visit(s.labeled());
        return;
    case StatementKind::If:
        visit(s.then_statement());
        if (auto otherwise = s.else_statement())
            visit(*otherwise);
        return;
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::Switch:
    case StatementKind::RangeFor:
    case StatementKind::Handler:
        visit(s.body());
        return;
    case StatementKind::Try:
        visit(s.body());
        for (Statement handler : s.handlers())
            visit(handler);
        return;
    default:
        return;
    }
}

/* what `s` holds itself, before or beside the statements directly in it
   (each_substatement): its expressions to `visit.add`, and its
   init-statement and its condition's declaration to `visit`, as they are
   written.  Left to the visitor, whose answers differ: a Declaration's
   variables, a RangeFor's variable, a Handler's type, an Assembly's
   operands */
template <class Visit> void each_in_header(Statement s, Visit &visit)
{
    switch (s.kind()) {
    case StatementKind::Return:
    case StatementKind::Expression:
    case StatementKind::ComputedGoto:
        visit.add(s.operand());
        return;
    case StatementKind::Case:
        visit.add(s.case_expression());
        visit.add(s.case_last_expression());
        return;
    case StatementKind::If:
        if (auto init = s.init_statement())
            visit(*init);
        visit.add(s.condition());
        return;
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::Switch:
        if (auto init = s.init_statement())
            visit(*init);
        if (auto declared = s.condition_declaration())
            visit(*declared);
        visit.add(s.loop_condition());
        visit.add(s.increment());
        return;
    case StatementKind::RangeFor:
        visit.add(s.range());
        return;
    default:
        return;
    }
}

/* [stmt.switch]/2: the case and default labels of a switch's body, in
   order, to `visit` (a nested switch has its own) */
template <class Visit> void each_case(Statement s, Visit &visit)
{
    struct Inner {
        Visit &visit;
        void operator()(Statement inner)
        {
            each_case(inner, visit);
        }
    };
    if (s.kind() == StatementKind::Switch)
        return;
    if (s.kind() == StatementKind::Case)
        visit(s);
    Inner inner{visit};
    each_substatement(s, inner);
}

/* whether a jump may lead into `s`: a label is in it (not a case of a switch
   within it, `in_switch`, which that switch alone leads to) */
inline bool holds_label(Statement s, bool in_switch = false)
{
    struct Inner {
        bool in_switch = false;
        bool found = false;
        void operator()(Statement inner)
        {
            found = found || holds_label(inner, in_switch);
        }
    };
    if ((s.kind() == StatementKind::Case && !in_switch) ||
        s.kind() == StatementKind::Label)
        return true;
    Inner inner{.in_switch = in_switch || s.kind() == StatementKind::Switch};
    each_substatement(s, inner);
    return inner.found;
}

} // namespace cplusplus::sema2
