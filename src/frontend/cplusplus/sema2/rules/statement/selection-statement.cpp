/*
 * selection-statement.cpp: [stmt.select] Selection statements.
 *
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 */
#include "../../context/expression-nodes.h"
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../template/implied-checks.h"

#include <array>
#include <utility>
#include "../../context/restore.h"
#include "../expression/expressions.h"
#include "../declaration/attributes.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [dcl.attr.likelihood]/1: the attribute-token of a substatement as written */
static Likelihood written_likelihood(Context &context, SyntaxElement written)
{
    Likelihood found = Likelihood::Unknown;
    if (!written)
        return found;
    auto attribute = [&](const syntax::SyntaxAttribute &a) {
        auto rule = attribute_rule(context, a);
        if (rule && rule->meaning == AttributeMeaning::Likely)
            found = Likelihood::Likely;
        else if (rule && rule->meaning == AttributeMeaning::Unlikely)
            found = Likelihood::Unlikely;
    };
    syntax::Statement(written).visit(Overloaded{
        [&](syntax::Statement) {},
        [&](AttributedStatement s) {
            syntax::each_attribute(syntax::attributed_parts(s).attributes,
                                   attribute);
        },
    });
    return found;
}

/* ... of an if's condition: the first substatement's, or the opposite of the
   second's */
static Likelihood condition_likelihood(Context &context,
                                       const syntax::SelectionParts &parts)
{
    const Likelihood first = written_likelihood(context, parts.then);
    if (first != Likelihood::Unknown)
        return first;
    switch (written_likelihood(context, parts.otherwise)) {
    case Likelihood::Likely:
        return Likelihood::Unlikely;
    case Likelihood::Unlikely:
        return Likelihood::Likely;
    case Likelihood::Unknown:
        break;
    }
    return Likelihood::Unknown;
}

/* [stmt.select]/2: "The substatement in a selection-statement (each
   substatement, in the else form of the if statement) implicitly defines
   a block scope" */
Analysed<Statement> StatementRules::substatement(SyntaxElement written,
                                                 ScopeEntry entry,
                                                 BlockNumber number)
{
    BlockScope block(context, number);
    context.restrict_entry(entry);
    Context::Nesting inner = context.nesting;
    inner.controlled = context.scope();
    Restore<Context::Nesting> nesting(context.nesting, inner);
    ImpliedChecks checks(context, context.saved_checks);
    auto analysed = statement(syntax::Statement(written));
    /* [temp.names]/7: a discardable substatement keeps its own constrained
       aliases' checks, not the enclosing statement (a compound one's
       statements keep theirs) */
    if (entry != ScopeEntry::ConstexprIf || checks.empty() || !analysed)
        return analysed;
    Location at = context.location(written);
    Expression held = checks.requires_expression(at);
    ScratchFrame<sema2::Statement> both(context.scratch);
    both.append(new (context) StaticAssertNode(at, held, 0));
    both.append(*analysed);
    return new (context) CompoundNode(at, both);
}

/* [stmt.if]/1: "If the condition ([stmt.select]) yields true the first
   substatement is executed.  If the else part of the selection statement
   is present and the condition yields false, the second substatement is
   executed."  /3: the init-statement's names are in scope to the end of
   the statement, as if it were a block */
Analysed<Statement>
StatementRules::selection_statement(SelectionStatement written)
{
    syntax::SelectionParts parts = syntax::selection_parts(written);
    if (parts.is_switch)
        return switch_statement(written, parts);
    if (parts.qualifier && !parts.qualifier.is(StandardKeyword::Constexpr))
        return consteval_if(written, parts);
    BlockScope block(context);
    Optional<Statement> init;
    Failures failed;
    if (parts.init) {
        auto analysed = statement(syntax::Statement(parts.init));
        if (analysed)
            init = *analysed;
        else
            failed.add(analysed);
    }
    Restore<bool> constant(context.within.constant_condition,
                           static_cast<bool>(parts.qualifier));
    auto analysed = condition(parts.condition);
    if (!analysed) {
        if (parts.condition.is(SyntaxKind::Condition))
            context.declarator_refused(
                ConditionDeclaration(parts.condition).declarator());
        failed.add(analysed);
        /* (the substatements all the same, unless which of them is
           discarded is unknown) */
        if (!parts.qualifier) {
            failed.add(substatement(parts.then));
            if (parts.otherwise)
                failed.add(substatement(parts.otherwise));
        }
        return failed.failed();
    }
    Expression tested = (*analysed).value;
    /* /3: the condition's variable, as the init-statement's, is made once:
       the init-statement is then in a block around the statement */
    Optional<Statement> outer;
    if (auto declared = (*analysed).declaration) {
        outer = init;
        init = declared;
    }
    context.within.constant_condition = false;
    /* [stmt.if]/2: "If the value of the converted condition is false, the
       first substatement is a discarded statement, otherwise the second
       substatement, if present, is a discarded statement." */
    ScopeEntry entry = ScopeEntry::Free;
    Optional<bool> taken_first;
    if (parts.qualifier) {
        entry = ScopeEntry::ConstexprIf;
        if (!tested.is_value_dependent()) {
            auto held = constexpr_if_value(tested);
            if (!held)
                return held.failure();
            taken_first = *held;
        }
    }
    Context::Nesting inner = context.nesting;
    bool discarded = inner.discarded;
    inner.discarded = discarded || (taken_first && !*taken_first);
    Restore<Context::Nesting> nesting(context.nesting, inner);
    auto then = substatement(parts.then, entry);
    failed.add(then);
    Optional<Statement> otherwise;
    context.nesting.discarded = discarded || (taken_first && *taken_first);
    if (parts.otherwise) {
        auto second = substatement(parts.otherwise, entry);
        if (second)
            otherwise = *second;
        else
            failed.add(second);
    }
    if (failed)
        return failed.failed();
    Location at = context.location(written);
    if (!parts.qualifier)
        return after(at, outer,
                     new (context)
                         IfNode(at, init, tested, *then, otherwise, false,
                                condition_likelihood(context, parts)));
    if (!taken_first)
        return after(at, outer,
                     new (context)
                         IfNode(at, init, tested, *then, otherwise, true));
    Optional<Statement> taken = otherwise;
    if (*taken_first)
        taken = *then;
    return after(at, outer, constexpr_if_taken(at, init, taken));
}

/* [ext:clang_later_edition_features], C++23: if consteval: its first substatement
   is executed in a manifestly constant-evaluated context, the second in
   any other: an if of what __builtin_is_constant_evaluated() is */
Analysed<Statement>
StatementRules::consteval_if(SelectionStatement written,
                             const syntax::SelectionParts &parts)
{
    Location at = context.location(written);
    bool negated = !parts.qualifier.is(StandardKeyword::Consteval);
    BlockScope block(context);
    std::array<Optional<Statement>, 2> made;
    std::array<SyntaxElement, 2> substatements = {parts.then, parts.otherwise};
    /* (each substatement's errors are its own) */
    Failures failed;
    for (uint32_t i = 0; i < 2; i++) {
        if (!substatements[i])
            continue;
        Context::Nesting inner = context.nesting;
        /* (the one constant evaluation executes is an immediate function
           context) */
        inner.immediate = inner.immediate || (i == 0) != negated;
        Restore<Context::Nesting> nesting(context.nesting, inner);
        auto analysed = substatement(substatements[i], ScopeEntry::ConstexprIf);
        if (!analysed) {
            failed.add(analysed.failure());
            continue;
        }
        made[i] = *analysed;
    }
    if (failed)
        return failed.failed();
    if (negated)
        std::swap(made[0], made[1]);
    if (!made[0])
        made[0] =
            Statement(new (context) ExpressionStatementNode(at, none_value));
    Expression evaluated = new (context)
        TypeTraitExpression(at, Type::fundamental(FundamentalType::Bool), 0,
                            TypeTraitKind::IsConstantEvaluated, {});
    return new (context) ConstevalIfNode(at, evaluated, *made[0], made[1]);
}

Analysed<bool> StatementRules::constexpr_if_value(Expression condition)
{
    InitializationRules initialization(context);
    auto value = initialization.constant_value(condition);
    if (!value)
        return value.failure();
    if (!*value) {
        Failed failed = context.ill_formed(
            condition.where(), "stmt.if",
            "constexpr if condition is not a constant expression");
        initialization.explain_not_constant(condition, condition.type());
        return failed;
    }
    return !(**value == ConstantValue{});
}

/* the statement a constexpr if of this value is: its init-statement and
   the substatement not discarded */
Statement StatementRules::constexpr_if_taken(Location at,
                                             Optional<Statement> init,
                                             Optional<Statement> taken)
{
    if (!taken)
        taken =
            Statement(new (context) ExpressionStatementNode(at, none_value));
    if (!init)
        return *taken;
    ScratchFrame<Statement> both(context.scratch);
    both.append(*init);
    both.append(*taken);
    return new (context) CompoundNode(at, both);
}

} // namespace cplusplus::sema2
