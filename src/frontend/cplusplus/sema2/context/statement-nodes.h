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
    /* (`tail`: [ext:clang_musttail]) */
    ReturnNode(Location at, Optional<Expression> operand, bool tail = false)
        : StatementNode(at, StatementKind::Return,
                        {.operand = index_of(operand)})
    {
        record.tail = tail;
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

/* [ext:clang_later_edition_features]: [[assume(operand)]]; */
struct AssumeNode : StatementNode {
    AssumeNode(Location at, Expression operand)
        : StatementNode(at, StatementKind::Assume, {.operand = operand.index()})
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
    DeclarationNode(Location at, const ScratchFrame<Variable> &declared,
                    Optional<DeclarationIndex> type = none_value)
        : StatementNode(at, StatementKind::Declaration, {.operand = none_value})
    {
        record.payload.declared = {
            .variables = made_in().listed(declared.span()), .type = type};
    }
};

/* [stmt.block]: a compound statement of these statements */
struct CompoundNode : StatementNode {
    /* (`end`: its closing brace) */
    CompoundNode(Location at, const ScratchFrame<Statement> &statements,
                 Location end)
        : StatementNode(at, StatementKind::Compound,
                        {.block = {.statements = {}, .end = end}})
    {
        record.payload.block.statements = made_in().listed(statements.span());
    }
    CompoundNode(Location at, const ScratchFrame<Statement> &statements)
        : CompoundNode(at, statements, at)
    {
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

/* [stmt.while], [stmt.for]: a loop (`kind` While or For) whose condition is
   the declaration `declared`, made by each iteration, of the value
   `condition` */
struct ConditionLoopNode : LoopNode {
    ConditionLoopNode(StatementKind kind, Location at, Statement declared,
                      Expression condition, Optional<Expression> increment,
                      Statement body)
        : LoopNode(kind, at, declared, condition, increment, body)
    {
        record.condition_declared = true;
    }
};

/* [stmt.ranged]: a template's, of the type-dependent `range`; `written`
   a DeclaredValue of the type the variable is declared with */
struct RangeForNode : StatementNode {
    RangeForNode(Location at, Expression range, Variable variable,
                 Expression written, Statement body, bool awaits)
        : StatementNode(at, StatementKind::RangeFor, {.operand = none_value})
    {
        record.payload.ranged = {.range = range.index(),
                                 .variable = variable.index(),
                                 .declared = written.index(),
                                 .body = body.index()};
        record.awaits = awaits;
    }
};

/* [stmt.label]: a case label of `value` (none: default), to `last` when it
   is a GNU case range */
struct CaseNode : StatementNode {
    CaseNode(Location at, Optional<Expression> value, Optional<Expression> last,
             Statement labeled)
        : StatementNode(at, StatementKind::Case,
                        {.labeled = {.value = index_of(value),
                                     .last = index_of(last),
                                     .statement = labeled.index()}})
    {
    }
};

/* [stmt.label], [ext:gnu_local_labels], [stmt.goto]: `kind` Label or
   LocalLabel, before `labeled`, or Goto */
struct LabelNode : StatementNode {
    LabelNode(StatementKind kind, Location at, Label label,
              Optional<Statement> labeled)
        : StatementNode(at, kind,
                        {.marked = {.label = label.index(),
                                    .statement = index_of(labeled)}})
    {
    }
};

/* [ext:gnu_labels_as_values]: goto * target */
struct ComputedGotoNode : StatementNode {
    ComputedGotoNode(Location at, Expression target)
        : StatementNode(at, StatementKind::ComputedGoto,
                        {.operand = target.index()})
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
           bool is_constexpr = false,
           Likelihood likelihood = Likelihood::Unknown)
        : StatementNode(at, StatementKind::If,
                        {.selection = {.init = index_of(init),
                                       .condition = condition.index(),
                                       .then = then.index(),
                                       .otherwise = index_of(otherwise)}})
    {
        record.constant = is_constexpr;
        record.likelihood = likelihood;
    }
};

/* [ext:clang_later_edition_features]: if consteval, an if of
   `evaluated`, what __builtin_is_constant_evaluated() is */
struct ConstevalIfNode : IfNode {
    ConstevalIfNode(Location at, Expression evaluated, Statement then,
                    Optional<Statement> otherwise)
        : IfNode(at, none_value, evaluated, then, otherwise)
    {
        record.consteval_ = true;
    }
};

/* [ext:gnu_asm_statements] */
struct AssemblyNode : StatementNode {
    AssemblyNode(Location at, Assembly assembly)
        : StatementNode(at, StatementKind::Assembly,
                        {.assembly = assembly.index()})
    {
    }
};

} // namespace cplusplus::sema2
