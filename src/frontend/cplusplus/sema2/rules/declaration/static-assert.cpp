/*
 * static-assert.cpp: [dcl.pre]/6 the static_assert-declaration, ported
 * from the old analysis's static_assert_declaration, with clang's
 * messages: the failed requirement printed as clang prints expressions,
 * and the values of a binary operator's operands.
 *
 *     static_assert-declaration:
 *         static_assert ( constant-expression ) ;
 *         static_assert ( constant-expression , string-literal ) ;
 */
#include "../template/unexpanded-packs.h"
#include "attributes.h"
#include "declarations.h"
#include "../../context/expression-printer.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "static-assert.h"

#include <bit>

namespace cplusplus::sema2
{

namespace
{

/* the expression without the implicit conversions after its value is
   read (its value is the operand's, of the operand's type) */
Expression unconverted(Expression e)
{
    while (e.kind() == ExpressionKind::Conversion && !e.is_explicit())
        e = e.operand();
    return e;
}

/* a piece of a string-literal appended to `message` without its quotes;
   false for one with a prefix or an escape (not read yet) */
bool append_piece(Context &context, SyntaxElement piece,
                  common::Buffer *message)
{
    OwnedBuffer spelled;
    size_t n = context.spelling(piece, spelled.get());
    /* ([lex.string]/9: adjacent string-literals are one token here,
       spelled as written: each "..." in turn, blanks between) */
    const char *p = spelled.data();
    const char *end = p + n;
    while (p < end) {
        if (*p == ' ' || *p == '\t' || *p == '\n') {
            p++;
            continue;
        }
        if (*p != '"')
            return false;
        const char *close = p + 1;
        while (close < end && *close != '"' && *close != '\\')
            close++;
        if (close == end || *close != '"')
            return false;
        common::buffer_append(message, p + 1,
                              static_cast<size_t>(close - p - 1));
        p = close + 1;
    }
    return true;
}

/* [impl.clang] the error: "due to requirement" when the condition is no
   literal, ": message" when one is written, empty too */
static Failed assertion_failed(Context &context, Location at,
                               const DiagnosticText &shown,
                               Optional<const char *> message)
{
    DiagnosticText text;
    text.append("static assertion failed");
    if (!shown.empty())
        context.format(text, " due to requirement '{}'", shown.text());
    if (message)
        context.format(text, ": {}", *message);
    return context.ill_formed(at, "dcl.pre", text.text());
}

/* [impl.clang] an operand whose value says more than it does: not a
   literal, nor a sign on one; of the binary operators, only arithmetic
   ones */
bool useful_to_print(Expression e)
{
    e = written_expression(e);
    switch (e.kind()) {
    case ExpressionKind::Literal:
        return false;
    case ExpressionKind::Unary:
        return useful_to_print(e.operand());
    case ExpressionKind::Binary:
        switch (e.binary_operator()) {
        case BinaryOperator::Less:
        case BinaryOperator::Greater:
        case BinaryOperator::LessEqual:
        case BinaryOperator::GreaterEqual:
        case BinaryOperator::Equal:
        case BinaryOperator::NotEqual:
            return false;
        default:
            return true;
        }
    default:
        return true;
    }
}

} // namespace

/* [dcl.pre]/6: "In a static_assert-declaration, the constant-expression
   shall be a contextually converted constant expression of type bool
   ([expr.const]).  If the value of the expression when so converted is
   true, the declaration has no effect.  Otherwise, the program is
   ill-formed, and the resulting diagnostic message ([intro.compliance])
   shall include the text of the string-literal, if one is supplied" */
Checked
StaticAssertRules::static_assert_declaration(StaticAssertDeclaration written)
{
    auto kept = static_assert_kept(written);
    if (!kept)
        return kept.failure();
    /* [temp.res]/8: in a class template, for each specialization */
    if (*kept && context.scope().kind() == ScopeKind::Class)
        context.keep_static_assert(
            context.location(written),
            {.condition = **kept,
             .written = SyntaxRef(written).index().index()});
    else if (*kept)
        return context.not_yet(written, "temp.res",
                               "a value-dependent static_assert outside a "
                               "class or a function's body");
    return done;
}

/* [temp.res]/8: the condition, kept when it is value-dependent (none: it
   is not, and was evaluated) */
Analysed<Optional<Expression>>
StaticAssertRules::static_assert_kept(StaticAssertDeclaration written)
{
    SyntaxElement condition = syntax::static_assert_condition(written);
    uint32_t explained = context.constraint_failures.assignments.size();
    auto analysed = [&] {
        /* (manifestly constant-evaluated, [expr.const]/14: its consteval
           calls are no immediate invocations of their own) */
        Restore<bool> constant(context.within.constant_condition, true);
        return ExpressionRules(context).expression(condition);
    }();
    if (!analysed)
        return analysed.failure();
    if (Checked checked =
            expanded(context, *analysed, analysed->where(), "static assertion");
        !checked)
        return checked.failure();
    /* [temp.res]/8, [ext:clang_later_edition_features]: CWG2518: in a
       templated entity's definition the assertion, failed or not, waits for
       an instantiation */
    if (analysed->is_type_dependent() || analysed->is_value_dependent() ||
        context.in_template()) {
        if (context.in_template() || context.scope().kind() == ScopeKind::Class)
            return Optional<Expression>(*analysed);
        /* [expr.prim.req]/5: an invalid requirement, of no template: made
           again, it is false */
        Substitution again(context, analysed->where());
        analysed = again.expression(*analysed);
        if (!analysed)
            return analysed.failure();
        if (analysed->is_type_dependent() || analysed->is_value_dependent())
            return Optional<Expression>(*analysed);
    }
    if (Checked held = static_assert_holds(written, *analysed); !held) {
        if (!context.is_trapping() &&
            TemplateRules(context).explained_by_assignment(*analysed))
            TemplateRules(context).explain_assignments(explained);
        /* (and of the trait itself) */
        if (!context.is_trapping() &&
            analysed->kind() == ExpressionKind::TypeTrait &&
            analysed->trait() == TypeTraitKind::IsAssignable) {
            ScratchFrame<Type> types(context.scratch);
            for (Type type : analysed->trait_arguments())
                types.append(type);
            ExpressionRules(context).explain_assignment(analysed->where(),
                                                        types[0], types[1]);
        }
        return held.failure();
    }
    return Optional<Expression>();
}

Checked StaticAssertRules::instantiated_assertion(uint32_t written,
                                                  Expression condition,
                                                  Location at)
{
    if (written) {
        SyntaxElement node = SyntaxRef(NodeIndex(written));
        if (node.is(SyntaxKind::GnuAttribute))
            return instantiated_annotation(context, node, condition, at);
        return static_assert_holds(StaticAssertDeclaration(node), condition);
    }
    /* (a requires-expression of no dependent argument: its value) */
    auto held = InitializationRules(context).constant_value(condition);
    if (!held)
        return held.failure();
    bool holds = *held && !(**held == ConstantValue{});
    /* [dcl.typedef]/6 (ImpliedChecks::take_redeclared) */
    if (!holds && condition.kind() == ExpressionKind::TypeTrait)
        return context.ill_formed(at, "dcl.typedef",
                                  "typedef redefinition with different types "
                                  "('{}' vs '{}')",
                                  condition.trait_argument(0),
                                  condition.trait_argument(1));
    if (!holds)
        return context.ill_formed(at, "temp.names",
                                  "constraints not satisfied for an alias "
                                  "template named here");
    return done;
}

/* [dcl.pre]/6 of the condition `analysed`, which depends on no template
   parameter */
Checked StaticAssertRules::static_assert_holds(StaticAssertDeclaration written,
                                               Expression analysed)
{
    SyntaxElement condition = syntax::static_assert_condition(written);
    InitializationRules initialization(context);
    ConstantExpressionRules(context).constant_evaluated(analysed);
    Expression converted = analysed;
    if (!analysed.type().is_arithmetic()) {
        /* a class, an enumeration, a pointer, a pointer to member or
           std::nullptr_t: converted as a condition is ([conv]/4) */
        ExpressionRules expressions(context);
        auto truth = expressions.contextually_converted(
            context.location(condition), analysed);
        if (!truth)
            return truth.failure();
        if (!*truth)
            return expressions.not_contextually_bool(
                context.location(condition), analysed);
        converted = **truth;
    }
    auto prvalue = initialization.pointer_value(converted);
    if (!prvalue)
        return prvalue.failure();
    Type type = prvalue->type();
    auto value = initialization.constant_value(*prvalue);
    if (!value)
        return value.failure();
    if (!*value) {
        Failed failed = context.ill_formed(
            condition, "dcl.pre",
            "static assertion expression is not an integral constant "
            "expression");
        initialization.explain_not_constant(*prvalue, type);
        return failed;
    }
    /* [conv.bool]/1: zero is false */
    bool holds = !(**value == ConstantValue{});
    if (type.is_floating_point())
        holds = common::softfloat_is_nonzero(
            context.binary128_of(**value, type.representation()));
    if (holds)
        return done;
    return static_assert_failed(written, *prvalue);
}

bool StaticAssertRules::message_text(Context &context, SyntaxElement literal,
                                     common::Buffer *message)
{
    if (literal.is_token())
        return append_piece(context, literal, message);
    bool read = true;
    for (SyntaxElement piece : syntax::string_literal_pieces(literal))
        read = read && append_piece(context, piece, message);
    return read;
}

/* [impl.clang]: the first condition of those && joins that is false, and is
   no literal */
static Optional<Expression> failed_condition(Context &context, Expression e)
{
    Expression written = written_expression(e);
    if (written.kind() == ExpressionKind::Logical && written.is_logical_and()) {
        if (auto left = failed_condition(context, written.left()))
            return left;
        return failed_condition(context, written.right());
    }
    if (written.kind() == ExpressionKind::Literal &&
        TemplateRules(context).unmet_concept(written))
        return written;
    if (written.kind() == ExpressionKind::Literal)
        return none_value;
    auto value = InitializationRules(context).constant_value(e);
    if (!value || !*value || !(**value == ConstantValue{}))
        return none_value;
    return written;
}

/* [impl.clang] "static assertion failed", "due to requirement 'E'" unless
   E is a literal, ": message"; and of a binary operator, a note of its
   operands' values */
Failed StaticAssertRules::static_assert_failed(StaticAssertDeclaration written,
                                               Expression condition)
{
    /* the string-literal's text: one token or several concatenated
       ([lex.string]/9), without its quotes */
    OwnedBuffer message;
    Optional<const char *> told;
    if (SyntaxElement literal = syntax::static_assert_message(written)) {
        if (!message_text(context, literal, message.get()))
            return context.not_yet(literal, "lex.string",
                                   "a static_assert message with a prefix "
                                   "or an escape");
        told = message.data();
    }
    Expression whole = written_expression(condition);
    Expression shown = failed_condition(context, condition).value_or(whole);
    DiagnosticText requirement;
    if (shown.kind() != ExpressionKind::Literal)
        ExpressionPrinter(context, requirement).print_written(shown, 99);
    /* [impl.clang] the failed requirement is reported without its
       parentheses; with none to print, the condition as written */
    SyntaxElement reported = syntax::static_assert_condition(written);
    if (shown.kind() != ExpressionKind::Literal)
        reported = syntax::without_parentheses(reported);
    Location at = context.location(reported);
    if (shown != whole && shown.kind() != ExpressionKind::Literal)
        at = context.qualified_start(beginning(shown));
    Failed failed = assertion_failed(context, at, requirement, told);
    if (auto asked = TemplateRules(context).unmet_concept(shown);
        asked && !context.is_trapping())
        TemplateRules(context).explain_concept(
            *asked, context.qualified_start(shown.where()), "because");
    if (shown.kind() != ExpressionKind::Binary)
        return failed;
    Expression left = unconverted(shown.left());
    Expression right = unconverted(shown.right());
    if (!useful_to_print(left) && !useful_to_print(right))
        return failed;
    if (left.type().is_integral() &&
        left.type().fundamental_type() == FundamentalType::Bool &&
        right.type().is_integral() &&
        right.type().fundamental_type() == FundamentalType::Bool)
        return failed;
    InitializationRules initialization(context);
    auto l = initialization.constant_value(left);
    auto r = initialization.constant_value(right);
    if (!l || !r || !*l || !*r)
        return failed;
    /* (an address that is not null has no number to show) */
    if ((ExpressionPrinter::holds_address(left.type()) &&
         !(**l == ConstantValue{})) ||
        (ExpressionPrinter::holds_address(right.type()) &&
         !(**r == ConstantValue{})))
        return failed;
    DiagnosticText values;
    ExpressionPrinter(context, values)
        .operation(**l, left.type(), shown.binary_operator(), **r,
                   right.type());
    context.note(shown.where(), "expression evaluates to '{}'", values.text());
    return failed;
}

} // namespace cplusplus::sema2
