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
#include "statements.h"

#include <string.h>

namespace cplusplus::sema2
{

namespace
{

/* the attributes of a statement that sema2 knows, each as written first */
struct StatementAttributes {
    Context &context;
    SyntaxElement fallthrough, fallthrough_arguments;
    SyntaxElement unknown;

    /* the identifier without GNU's __ around it, under no namespace or
       one of the implementations' (std's own, clang's or GNU's) */
    bool is(const syntax::SyntaxAttribute &a, const char *name) const
    {
        size_t length = 0;
        const char *spelled = context.spelling(context.name(a.name), &length);
        if (length > 4 && spelled[0] == '_' && spelled[1] == '_' &&
            spelled[length - 1] == '_' && spelled[length - 2] == '_') {
            spelled += 2;
            length -= 4;
        }
        return length == strlen(name) && !memcmp(spelled, name, length);
    }
    bool std_or_vendor(const syntax::SyntaxAttribute &a) const
    {
        if (!a.scope || a.gnu)
            return true;
        size_t length = 0;
        const char *scope = context.spelling(context.name(a.scope), &length);
        return (length == 5 && !memcmp(scope, "clang", 5)) ||
               (length == 3 && !memcmp(scope, "gnu", 3));
    }
    void operator()(const syntax::SyntaxAttribute &a)
    {
        if (a.other || !a.name.is_token()) {
            if (!unknown)
                unknown = a.other;
            return;
        }
        /* [dcl.attr.fallthrough]/1, also clang::fallthrough and GNU's */
        if (std_or_vendor(a) && is(a, "fallthrough")) {
            if (!fallthrough) {
                fallthrough = a.name;
                fallthrough_arguments = a.arguments;
            }
            return;
        }
        /* [dcl.attr.likelihood]: a hint only */
        if (!a.scope && !a.gnu && (is(a, "likely") || is(a, "unlikely")))
            return;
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
    return context.jump(StatementKind::Fallthrough, context.location(written));
}

/* [dcl.attr.fallthrough]/1: "The next statement that would be executed
   after a fallthrough statement shall be a labeled statement whose label
   is a case label or default label for the same switch statement": of a
   block's statements, one followed by a statement that is not a case
   label; `last`: the block is the switch's body, after which nothing of
   the switch is executed (a fallthrough statement last in another block
   is not checked) */
Checked StatementRules::fallthrough_precedes_label(Statement block, bool last)
{
    Optional<Statement> pending;
    bool followed_by_other = false;
    for (Statement s : block.statements()) {
        if (pending && s.kind() != StatementKind::Case) {
            followed_by_other = true;
            break;
        }
        pending = none_value;
        Statement tail = s;
        while (tail.kind() == StatementKind::Case)
            tail = tail.labeled();
        if (tail.kind() == StatementKind::Fallthrough)
            pending = tail;
    }
    if (!pending || (!followed_by_other && !last))
        return done;
    return context.ill_formed(pending->where(), "dcl.attr.fallthrough",
                              "fallthrough annotation does not directly "
                              "precede switch label");
}

} // namespace cplusplus::sema2
