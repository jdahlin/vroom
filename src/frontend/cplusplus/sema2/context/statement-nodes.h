/*
 * statement-nodes.h: statements that make themselves, as expressions do
 * (expression-nodes.h).  A rule writes
 *
 *     return new (context) ReturnNode(at, operand);
 *
 * (`at` a Location) and Context keeps no factory per kind.  The nodes are
 * named for the statement they make, with Node: the syntax views have the
 * grammar's names.
 */
#pragma once

#include "staged-node.h"

namespace cplusplus::sema2
{

/* what every statement node shares: its context and its record */
class StatementNode : public StagedNode
{
  protected:
    // `context` is operator new's, kept: NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    StatementNode(Location at, StatementKind kind,
                  const Storage::StatementRecord::Payload &payload)
        : context(header_context(this)),
          record({.kind = kind, .where = at, .payload = payload})
    {
    }
    Context &made_in() const
    {
        return *context;
    }
    static Optional<ExpressionIndex> index_of(Optional<Expression> e)
    {
        if (!e)
            return none_value;
        return e->index();
    }
    static Optional<StatementIndex> index_of(Optional<Statement> s)
    {
        if (!s)
            return none_value;
        return s->index();
    }

  private:
    friend class Statement;
    Context *context;

  protected:
    /* (after `context`, which its initializer reads) */
    Storage::StatementRecord record;
};

/* [stmt.return]: return, of its operand if any */
struct ReturnNode : StatementNode {
    ReturnNode(Location at, Optional<Expression> operand)
        : StatementNode(at, StatementKind::Return,
                        {.operand = index_of(operand)})
    {
    }
};

/* [stmt.expr]: an expression evaluated for its effects (none: the null
   statement) */
struct ExpressionStatementNode : StatementNode {
    ExpressionStatementNode(Location at, Optional<Expression> operand)
        : StatementNode(at, StatementKind::Expression,
                        {.operand = index_of(operand)})
    {
    }
};

/* [temp.res]/8: a static_assert-declaration of a value-dependent
   condition, `written` its syntax node */
struct StaticAssertNode : StatementNode {
    StaticAssertNode(Location at, Expression condition, uint32_t written)
        : StatementNode(at, StatementKind::StaticAssert,
                        {.assertion = {.condition = condition.index(),
                                       .written = written}})
    {
    }
};

/* [stmt.dcl]: a declaration-statement of these variables */
struct DeclarationNode : StatementNode {
    DeclarationNode(Location at, const ScratchFrame<Variable> &declared)
        : StatementNode(at, StatementKind::Declaration, {.operand = none_value})
    {
        record.payload.variables = made_in().listed(declared.span());
    }
};

/* [stmt.block]: a compound statement of these statements */
struct CompoundNode : StatementNode {
    CompoundNode(Location at, const ScratchFrame<Statement> &statements)
        : StatementNode(at, StatementKind::Compound, {.operand = none_value})
    {
        record.payload.statements = made_in().listed(statements.span());
    }
};

/* [stmt.iter], [stmt.switch]: `kind` While, Do, For or Switch */
struct LoopNode : StatementNode {
    LoopNode(StatementKind kind, Location at, Optional<Statement> init,
             Optional<Expression> condition, Optional<Expression> increment,
             Statement body)
        : StatementNode(at, kind,
                        {.loop = {.init = index_of(init),
                                  .condition = index_of(condition),
                                  .increment = index_of(increment),
                                  .body = body.index()}})
    {
    }
};

/* [stmt.label]: a case label of `value` (none: default) */
struct CaseNode : StatementNode {
    CaseNode(Location at, Optional<uint64_t> value, Statement labeled)
        : StatementNode(
              at, StatementKind::Case,
              {.labeled = {.low = static_cast<uint32_t>(value.value_or(0)),
                           .high =
                               static_cast<uint32_t>(value.value_or(0) >> 32),
                           .is_default = !value,
                           .statement = labeled.index()}})
    {
    }
};

/* [stmt.break], [stmt.cont], [dcl.attr.fallthrough]: `kind` Break,
   Continue or Fallthrough */
struct JumpNode : StatementNode {
    JumpNode(StatementKind kind, Location at)
        : StatementNode(at, kind, {.operand = none_value})
    {
    }
};

/* [except.pre]: a try-block of `body` and its handlers */
struct TryNode : StatementNode {
    TryNode(Location at, Statement body,
            const ScratchFrame<Statement> &handlers)
        : StatementNode(at, StatementKind::Try, {.operand = none_value})
    {
        record.payload.guarded = {.body = body.index(),
                                  .handlers =
                                      made_in().listed(handlers.span())};
    }
};

/* [except.handle]: a handler for exceptions of type `caught` (none: of
   every type), `variable` what its exception-declaration declares */
struct HandlerNode : StatementNode {
    HandlerNode(Location at, Optional<Type> caught, Optional<Variable> variable,
                Statement body)
        : StatementNode(at, StatementKind::Handler, {.operand = none_value})
    {
        record.payload.handling = {
            .body = body.index(), .variable = none_value, .type = {}};
        if (caught)
            record.payload.handling.type = caught->stored();
        if (variable)
            record.payload.handling.variable = variable->index();
    }
};

/* [stmt.if] */
struct IfNode : StatementNode {
    IfNode(Location at, Optional<Statement> init, Expression condition,
           Statement then, Optional<Statement> otherwise,
           bool is_constexpr = false)
        : StatementNode(at, StatementKind::If,
                        {.selection = {.init = index_of(init),
                                       .condition = condition.index(),
                                       .then = then.index(),
                                       .otherwise = index_of(otherwise)}})
    {
        record.constant = is_constexpr;
    }
};

} // namespace cplusplus::sema2
