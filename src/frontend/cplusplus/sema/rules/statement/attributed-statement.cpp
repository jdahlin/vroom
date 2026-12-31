/*
 * attributed-statement.cpp: [stmt.pre]/1 a statement's
 * attribute-specifier-seq: [dcl.attr.fallthrough], [dcl.attr.likelihood]
 * and C++23's assume (an attribute the implementation does not know
 * the parser left out, as clang ignores it).
 *
 *     statement:
 *         attribute-specifier-seq_opt expression-statement
 *         ...
 */
module;

module cplusplus;

import :internal;
import :context;
import :rules_statement;
import :rules_declaration;
import :rules_expression;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

/* the attributes of a statement: fallthrough, as written first, each assume,
   and the first that is neither */
struct StatementAttributes {
    Context &context;
    ScratchFrame<syntax::SyntaxAttribute> &assumptions;
    SyntaxElement fallthrough;
    SyntaxElement other;
    SyntaxElement musttail;
    SyntaxElement ms_constexpr;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        auto found = attribute_rule(context, a);
        if (found && found->meaning == AttributeMeaning::Fallthrough) {
            if (!fallthrough)
                fallthrough = a.name;
            return;
        }
        if (found && found->meaning == AttributeMeaning::Musttail) {
            if (!context.has_tail_calls()) {
                /* [impl.clang] */
                context.warning(context.location(a.scope ? a.scope : a.name),
                                "unknown-attributes",
                                "unknown attribute '{}{}' ignored",
                                a.scope ? "clang::" : "", context.name(a.name));
                return;
            }
            musttail = a.name;
            return;
        }
        if (found && found->meaning == AttributeMeaning::Assume) {
            assumptions.append(a);
            return;
        }
        if (found && found->meaning == AttributeMeaning::MsConstexpr &&
            !ms_constexpr)
            ms_constexpr = a.name;
        if (!other && a.other)
            other = a.other;
        if (!other)
            other = a.name;
    }
};

/* a null statement: ; */
bool is_null_statement(SyntaxElement written)
{
    bool null_statement = false;
    syntax::Statement(written).visit(Overloaded{
        [&](syntax::Statement) {},
        [&](ExpressionStatement e) {
            null_statement = !syntax::expression_statement_operand(e);
        },
    });
    return null_statement;
}

} // namespace

/* [ext:clang_later_edition_features] C++23's [dcl.attr.assume]: its expression, contextually
   converted to bool, is not evaluated: checked in a constant evaluation
   alone.  [impl.clang]: one that may have side effects is ignored */
Analysed<Statement> StatementRules::assume(Location at, Expression operand,
                                           bool gnu)
{
    ExpressionRules expressions(context);
    auto converted = expressions.contextually_converted(at, operand);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return context.ill_formed(operand.where(), "conv",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  operand.type());
    if (!ExpressionRules::may_have_side_effects(context, **converted))
        return new (context) AssumeNode(at, **converted);
    if (!gnu)
        context.warning(operand.where(), "assume",
                        "assumption is ignored because it contains "
                        "(potential) side-effects");
    return new (context) ExpressionStatementNode(at, none_value);
}

/* ... of the attribute `a` of the null statement at `at` */
Analysed<Statement> StatementRules::assumption(Location at,
                                               const syntax::SyntaxAttribute &a)
{
    if (!a.arguments)
        return context.ill_formed(a.name, "ext:clang_later_edition_features",
                                  "'assume' attribute takes one argument");
    SyntaxElement only = syntax::attribute_only_argument(a.arguments);
    /* (the parser keeps GNU's arguments as tokens) */
    if (!only)
        return context.not_yet(a.name, "ext:clang_later_edition_features",
                               "this argument of 'assume'");
    auto operand = ExpressionRules(context).expression(only);
    if (!operand)
        return operand.failure();
    if (Checked whole =
            expanded(context, *operand, operand->where(), "expression");
        !whole)
        return whole.failure();
    return assume(at, *operand, a.gnu);
}

Analysed<Statement>
StatementRules::attributed_statement(AttributedStatement written)
{
    syntax::AttributedParts parts = syntax::attributed_parts(written);
    ScratchFrame<syntax::SyntaxAttribute> assumptions(context.scratch);
    StatementAttributes seen{.context = context, .assumptions = assumptions};
    syntax::each_attribute(parts.attributes, seen);
    /* [dcl.attr.likelihood] and the implementation's hints: checked as
       any attribute (fallthrough's rules are below) */
    if (seen.other)
        if (Checked checked = attributes(context, parts.attributes,
                                         AttributeSubject::Statement);
            !checked)
            return checked.failure();
    /* (the statement is analysed all the same) */
    if (seen.ms_constexpr && !syntax::is_return(parts.statement))
        context.ill_formed(seen.ms_constexpr, "dcl.attr.grammar",
                           "'msvc::constexpr' attribute only applies to "
                           "functions and return statements");
    /* ([dcl.attr.likelihood]/1's likely with unlikely in one
       attribute-specifier-seq is the parser's to reject; an if reads them
       of its substatements: selection-statement.cpp) */
    if (!assumptions.empty()) {
        if (!is_null_statement(parts.statement))
            return context.ill_formed(assumptions[0].name,
                                      "ext:clang_later_edition_features",
                                      "'assume' attribute only applies to "
                                      "empty statements");
        if (seen.fallthrough)
            return context.not_yet(assumptions[0].name,
                                   "ext:clang_later_edition_features",
                                   "an assumption of a fallthrough statement");
        ScratchFrame<Statement> assumed(context.scratch);
        Failures failed;
        for (syntax::SyntaxAttribute a : assumptions) {
            auto one = assumption(context.location(written), a);
            if (one)
                assumed.append(*one);
            else
                failed.add(one.failure());
        }
        if (failed)
            return failed.failed();
        if (assumed.size() == 1)
            return assumed[0];
        return new (context) CompoundNode(context.location(written), assumed);
    }
    if (seen.musttail) {
        auto made = statement(syntax::Statement(parts.statement));
        if (!made)
            return made;
        if (made->kind() != StatementKind::Return)
            return context.ill_formed(seen.musttail, "ext:clang_musttail",
                                      "'clang::musttail' attribute only "
                                      "applies to return statements");
        return tail_return(*made);
    }
    if (!seen.fallthrough)
        return statement(syntax::Statement(parts.statement));
    /* [dcl.attr.fallthrough]/1: "A fallthrough statement may only appear
       within an enclosing switch statement"; "may be applied to a null
       statement" (its "no attribute-argument-clause" is the parser's) */
    if (!context.nesting.switch_type)
        return context.ill_formed(seen.fallthrough, "dcl.attr.fallthrough",
                                  "fallthrough annotation is outside switch "
                                  "statement");
    if (!is_null_statement(parts.statement))
        return context.ill_formed(seen.fallthrough, "dcl.attr.fallthrough",
                                  "'fallthrough' attribute only applies to "
                                  "empty statements");
    context.fallthroughs++;
    return new (context)
        JumpNode(StatementKind::Fallthrough, context.location(written));
}

/* a statement that executes nothing, which the next statement after a
   fallthrough statement is not: a null statement ([stmt.expr]/1), a block of
   such ones, a static_assert or a declaration of no variable */
static bool executes_nothing(Statement s)
{
    switch (s.kind()) {
    case StatementKind::Expression:
        return !s.operand();
    case StatementKind::StaticAssert:
        return true;
    case StatementKind::Declaration:
        return s.variables().empty();
    case StatementKind::Compound:
        for (Statement inner : s.statements())
            if (!executes_nothing(inner))
                return false;
        return true;
    default:
        return false;
    }
}

/* [dcl.attr.fallthrough]/1: the fallthrough statement executed last in
   `s`, whose next statement is the one after `s`: s itself, or the last
   of a labeled or compound statement, or of either substatement of an if
   (a loop's next statement is its next iteration: loop_body checks it; a
   switch's labels are its own) */
static Optional<Statement> pending_fallthrough(Statement s)
{
    switch (s.kind()) {
    case StatementKind::Fallthrough:
        return s;
    case StatementKind::Case:
    case StatementKind::Label:
        return pending_fallthrough(s.labeled());
    case StatementKind::Compound: {
        Optional<Statement> last;
        for (Statement inner : s.statements())
            if (!executes_nothing(inner))
                last = inner;
        if (!last)
            return none_value;
        return pending_fallthrough(*last);
    }
    case StatementKind::If: {
        if (auto then = pending_fallthrough(s.then_statement()))
            return then;
        if (auto otherwise = s.else_statement())
            return pending_fallthrough(*otherwise);
        return none_value;
    }
    default:
        return none_value;
    }
}

Failed StatementRules::fallthrough_misplaced(Statement fallthrough)
{
    return context.ill_formed(fallthrough.where(), "dcl.attr.fallthrough",
                              "fallthrough annotation does not directly "
                              "precede switch label");
}

/* [dcl.attr.fallthrough]/1: "The next statement that would be executed
   after a fallthrough statement shall be a labeled statement whose label
   is a case label or default label for the same switch statement and, if
   the fallthrough statement is contained in an iteration statement, the
   next statement shall be part of the same execution of the substatement
   of the innermost enclosing iteration statement": of a block's
   statements, one followed by a statement that is not a case label;
   `last`: the block is the switch's body, after which nothing of the
   switch is executed (another block's last is its enclosing statement's
   to check, through pending_fallthrough) */
Checked StatementRules::fallthrough_precedes_label(Statement block, bool last)
{
    Optional<Statement> pending;
    for (Statement s : block.statements()) {
        if (executes_nothing(s))
            continue;
        Statement next = s;
        while (next.kind() == StatementKind::Label)
            next = next.labeled();
        if (pending && next.kind() != StatementKind::Case)
            return fallthrough_misplaced(*pending);
        pending = pending_fallthrough(s);
    }
    if (pending && last)
        return fallthrough_misplaced(*pending);
    return done;
}

/* (the same of a loop's body, whose next statement is the loop's next
   iteration or what follows the loop: never in the same execution) */
Checked StatementRules::fallthrough_not_last(Statement body)
{
    if (auto pending = pending_fallthrough(body))
        return fallthrough_misplaced(*pending);
    return done;
}

} // namespace cplusplus::sema

} // extern "C++"
