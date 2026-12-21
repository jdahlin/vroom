/*
 * attributed-statement.cpp: [stmt.pre]/1 a statement's
 * attribute-specifier-seq: [dcl.attr.fallthrough] and
 * [dcl.attr.likelihood] (an attribute the implementation does not know
 * the parser left out, as clang ignores it).
 *
 *     statement:
 *         attribute-specifier-seq_opt expression-statement
 *         ...
 */
#include "../../context/statement-nodes.h"
#include "statements.h"

namespace cplusplus::sema2
{

namespace
{

/* the attributes of a statement that sema2 knows, each as written first */
struct StatementAttributes {
    Context &context;
    SyntaxElement fallthrough, fallthrough_arguments;
    SyntaxElement unknown;

    void operator()(const syntax::SyntaxAttribute &a)
    {
        switch (context.attribute_kind(a)) {
        /* [dcl.attr.fallthrough]/1, also clang::fallthrough and GNU's */
        case SourceReader::AttributeKind::Fallthrough:
            if (!fallthrough) {
                fallthrough = a.name;
                fallthrough_arguments = a.arguments;
            }
            return;
        /* [dcl.attr.likelihood]: a hint only */
        case SourceReader::AttributeKind::Likely:
        case SourceReader::AttributeKind::Unlikely:
            return;
        case SourceReader::AttributeKind::Other:
            break;
        }
        if (!unknown && a.other)
            unknown = a.other;
        if (!unknown)
            unknown = a.name;
    }
};

} // namespace

Analysed<Statement>
StatementRules::attributed_statement(AttributedStatement written)
{
    syntax::AttributedParts parts = syntax::attributed_parts(written);
    StatementAttributes seen{.context = context};
    syntax::each_attribute(parts.attributes, seen);
    if (seen.unknown)
        return context.not_yet(seen.unknown, "dcl.attr.grammar",
                               "this attribute on a statement");
    /* ([dcl.attr.likelihood]/1's likely with unlikely in one
       attribute-specifier-seq is the parser's to reject: they change
       nothing generated here) */
    if (!seen.fallthrough)
        return statement(syntax::Statement(parts.statement));
    /* [dcl.attr.fallthrough]/1: "no attribute-argument-clause shall be
       present"; "A fallthrough statement may only appear within an
       enclosing switch statement"; "may be applied to a null statement" */
    if (seen.fallthrough_arguments)
        return context.ill_formed(seen.fallthrough_arguments,
                                  "dcl.attr.fallthrough",
                                  "attribute 'fallthrough' cannot have an "
                                  "argument list");
    if (!context.nesting.switch_type)
        return context.ill_formed(seen.fallthrough, "dcl.attr.fallthrough",
                                  "fallthrough annotation is outside switch "
                                  "statement");
    bool null_statement = false;
    syntax::Statement(parts.statement)
        .visit(Overloaded{
            [&](syntax::Statement) {},
            [&](ExpressionStatement e) {
                null_statement = !syntax::expression_statement_operand(e);
            },
        });
    if (!null_statement)
        return context.ill_formed(seen.fallthrough, "dcl.attr.fallthrough",
                                  "'fallthrough' attribute only applies to "
                                  "empty statements");
    return new (context)
        JumpNode(StatementKind::Fallthrough, context.location(written));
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
        return pending_fallthrough(s.labeled());
    case StatementKind::Compound: {
        Optional<Statement> last;
        for (Statement inner : s.statements())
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
        if (pending && s.kind() != StatementKind::Case)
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

} // namespace cplusplus::sema2
