/*
 * postfix-expression.cpp: [expr.post] Postfix expressions, with the subclauses
 * that give its alternatives their meaning: [expr.sub], [expr.call],
 * [expr.type.conv], [expr.ref], [expr.post.incr], [expr.dynamic.cast],
 * [expr.typeid], [expr.static.cast], [expr.reinterpret.cast],
 * [expr.const.cast].
 *
 *     postfix-expression:
 *         primary-expression
 *         postfix-expression [ expr-or-braced-init-list ]
 *         postfix-expression ( expression-list_opt )
 *         simple-type-specifier ( expression-list_opt )
 *         typename-specifier ( expression-list_opt )
 *         simple-type-specifier braced-init-list
 *         typename-specifier braced-init-list
 *         postfix-expression . template_opt id-expression
 *         postfix-expression -> template_opt id-expression
 *         postfix-expression ++
 *         postfix-expression --
 *         dynamic_cast < type-id > ( expression )
 *         static_cast < type-id > ( expression )
 *         reinterpret_cast < type-id > ( expression )
 *         const_cast < type-id > ( expression )
 *         typeid ( expression )
 *         typeid ( type-id )
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* where the names that follow a decltype-specifier, each after its '::' and
   with any template-argument-list, end: tokens from the current one */
static unsigned after_qualified_names(Parser &p, unsigned ahead)
{
    while (p.at(PreprocessingOpOrPunc::ColonColon, ahead)) {
        ahead++;
        if (p.at(StandardKeyword::Template, ahead))
            ahead++;
        if (!p.at_identifier(ahead))
            return ahead;
        unsigned arguments = p.template_id_length(ahead + 1);
        ahead += 1 + arguments;
    }
    return ahead;
}

/*
 * [expr.post]/1: "Postfix expressions group left-to-right": what begins
 * one (a primary-expression, a type with its initializer, a named cast,
 * typeid) is the operand of the first suffix, and each suffix makes the
 * operand of the next.  With no suffix, the primary-expression passes
 * through.
 *
 * [expr.type.conv]/1: "A simple-type-specifier or typename-specifier
 * followed by a parenthesized optional expression-list or by a
 * braced-init-list (the initializer) constructs a value of the specified
 * type given the initializer."  A name begins this alternative when lookup
 * finds a type; otherwise it is a primary-expression.
 *
 * typename-specifier is P7's, as are the template after . and -> and a
 * member's template-id; a placeholder for a deduced type (auto(x),
 * P0849R8, C++23) is not n4861's.
 */
NodeIndex Parser::postfix_expression()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    NodeIndex n = 0;
    StandardKeyword k = keyword_of(peek());
    bool type = false;
    bool no_type = false;
    switch (k) {
    case StandardKeyword::DynamicCast:
    case StandardKeyword::StaticCast:
    case StandardKeyword::ReinterpretCast:
    case StandardKeyword::ConstCast:
        add_token();
        if (!accept(PreprocessingOpOrPunc::Less))
            return expected("'<' after the cast's keyword", "expr.post");
        {
            FlagSet closing(greater_is_operator, false);
            /* [temp.res]/5: the type-id of a static_cast ... */
            FlagSet only(type_id_only, true);
            type_id();
        }
        if (failed())
            return 0;
        if (!accept_closing_angle())
            return expected("'>' after the type-id", "expr.post");
        if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' before the cast's operand", "expr.post");
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' after the cast's operand", "expr.post");
        n = finish_node(SyntaxKind::PostfixExpression, mark, first);
        break;
    case StandardKeyword::Typeid:
        add_token();
        if (!at(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' after typeid", "expr.typeid");
        /* typeid ( type-id ) when the operand can be one
           ([dcl.ambig.res]/2) */
        if (!parenthesized_type_id(false, true)) {
            if (failed())
                return 0;
            add_token();
            expression();
            if (failed())
                return 0;
            if (!accept(PreprocessingOpOrPunc::RightParenthesis))
                return expected("')' after the operand of typeid",
                                "expr.typeid");
        }
        n = finish_node(SyntaxKind::PostfixExpression, mark, first);
        break;
    case StandardKeyword::Typename:
        /* [expr.type.conv]: typename-specifier ( expression-list_opt ) or
           braced-init-list */
        typename_specifier();
        type = true;
        break;
    case StandardKeyword::Auto:
        /* P0849R8 (C++23), [expr.type.conv]: auto ( expression-list_opt )
           and auto braced-init-list, a simple-type-specifier that is the
           placeholder; any other use of auto here is not an expression */
        if (!at(PreprocessingOpOrPunc::LeftParenthesis, 1) &&
            !at(PreprocessingOpOrPunc::LeftBrace, 1))
            return beyond_this_step();
        add_token();
        type = true;
        break;
    case StandardKeyword::Decltype:
        /* decltype-specifier :: begins a qualified-id */
        if (!at(PreprocessingOpOrPunc::ColonColon, group_end(1))) {
            if (at(StandardKeyword::Auto, 2))
                return beyond_this_step(); /* decltype(auto)(x): P0849R8 */
            decltype_specifier();
            type = true;
        } else if (at(PreprocessingOpOrPunc::LeftBrace,
                      after_qualified_names(*this, group_end(1)))) {
            /* (no { follows an id-expression: decltype(e)::T{x}) */
            simple_type_specifier_with_name();
            type = true;
        }
        break;
    default:
        /* [ext:gnu_float128], [ext:gnu_int128], [ext:clang_float16],
           [ext:microsoft_type_keywords] a simple-type-specifier of an
           explicit type conversion: __float128(x) */
        bool extension_type =
            (at(ExtensionKeyword::Float128) || at(ExtensionKeyword::Float16) ||
             at(ExtensionKeyword::Bfloat16) || at(ExtensionKeyword::Fp16) ||
             at(ExtensionKeyword::Int128) || at(ExtensionKeyword::Int64)) &&
            (at(PreprocessingOpOrPunc::LeftParenthesis, 1) ||
             at(PreprocessingOpOrPunc::LeftBrace, 1));
        if (is_simple_type_keyword(k) || extension_type) {
            add_token();
            type = true;
        } else if (at(ExtensionKeyword::BitInt)) {
            clang_bit_int_type_specifier();
            type = true;
        } else if (at(ExtensionKeyword::Typeof)) {
            gnu_typeof_specifier();
            type = true;
        } else if (pack_index_follows() && initializer_after_pack_index()) {
            /* [ext:clang_pack_indexing] a simple-type-specifier */
            clang_pack_index(SyntaxKind::ClangPackIndexSpecifier);
            type = true;
        } else if (at_identifier() || at(PreprocessingOpOrPunc::ColonColon)) {
            unsigned length = 0;
            const NameClass c = classify_name(0, &length, false, true);
            no_type = c == NameClass::NotAType && length == 1;
            if (c == NameClass::Type &&
                !at(PreprocessingOpOrPunc::ColonColon, length)) {
                if (at(PreprocessingOpOrPunc::Less, length))
                    return beyond_this_step(); /* a template-id: P7 */
                if (at(PreprocessingOpOrPunc::LeftParenthesis, length) ||
                    at(PreprocessingOpOrPunc::LeftBrace, length)) {
                    simple_type_specifier_with_name();
                    type = true;
                }
            } else if ((c == NameClass::Dependent || c == NameClass::Unknown) &&
                       length > 1 &&
                       at(PreprocessingOpOrPunc::LeftBrace, length)) {
                /* (no { follows an id-expression: a member of a class whose
                   members the parser does not know, A<int>::type::B{x}) */
                simple_type_specifier_with_name();
                type = true;
            }
        }
        break;
    }
    if (failed())
        return 0;
    if (type) {
        if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
            if (!parenthesized_expression_list(
                    "')' to close the expression-list", "expr.type.conv"))
                return 0;
        } else if (at(PreprocessingOpOrPunc::LeftBrace)) {
            if (list_initialization_missing())
                return 0;
            braced_init_list();
            if (failed())
                return 0;
        } else {
            return expected("'(' or a braced-init-list after the "
                            "simple-type-specifier",
                            "expr.type.conv");
        }
        n = finish_node(SyntaxKind::PostfixExpression, mark, first);
    } else if (!n) {
        n = primary_expression();
        if (failed())
            return 0;
    }
    return postfix_expression_suffixes(mark, first, n, no_type);
}

static bool begins_suffix(const Token &t)
{
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (t.op_or_punc) {
    case PreprocessingOpOrPunc::LeftBracket:
    case PreprocessingOpOrPunc::LeftParenthesis:
    case PreprocessingOpOrPunc::Dot:
    case PreprocessingOpOrPunc::Arrow:
    case PreprocessingOpOrPunc::PlusPlus:
    case PreprocessingOpOrPunc::MinusMinus:
        return true;
    default:
        return false;
    }
}

/* OPTIMIZATION: whether the cast-expression here begins with a literal, or
   with an identifier that the token after it leaves no other reading of than
   an id-expression: nearly every operand does */
bool Parser::at_plain_operand()
{
    const Token &t = peek();
    if (t.kind == TokenKind::Literal)
        return true;
    if (t.kind != TokenKind::Identifier)
        return false;
    const Token &next = peek(1);
    if (next.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (next.op_or_punc) {
    case PreprocessingOpOrPunc::ColonColon:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::LeftBrace:
    case PreprocessingOpOrPunc::Ellipsis:
        return false;
    case PreprocessingOpOrPunc::LeftParenthesis: {
        /* (a type's is a conversion, [expr.type.conv]) */
        unsigned length = 0;
        return classify_name(0, &length, false, true) == NameClass::NotAType;
    }
    default:
        return true;
    }
}

NodeIndex Parser::plain_operand()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    /* (whether the name is a dependent one, DeclaredNames::dependent_found) */
    const bool named = at_identifier();
    if (named)
        (void)names.lookup_unqualified(tokens.identifier(position));
    add_token();
    if (!begins_suffix(peek()))
        return 0;
    /* [temp.names]/3, as in postfix_expression */
    FlagSet greater(greater_is_operator, true);
    return postfix_expression_suffixes(mark, first, 0, named);
}

/* the suffixes after what begins a postfix-expression n, which starts at
   mark and first */
NodeIndex Parser::postfix_expression_suffixes(size_t mark, TokenIndex first,
                                              NodeIndex n, bool no_type)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    for (;;) {
        const bool call = no_type && at(PreprocessingOpOrPunc::LeftParenthesis);
        no_type = false;
        if (at(PreprocessingOpOrPunc::LeftBracket)) {
            /* [dcl.attr.grammar]/7: "Two consecutive left square bracket
               tokens shall appear only when introducing an
               attribute-specifier": a[[]{ return 0; }()] is ill-formed */
            if (at(PreprocessingOpOrPunc::LeftBracket, 1))
                return misplaced_attribute_brackets();
            add_token();
            if (b.has(LanguageFeature::MultidimensionalSubscript)) {
                /* P2128R6 (C++23):
                       postfix-expression [ expression-list_opt ] */
                if (!at(PreprocessingOpOrPunc::RightBracket))
                    expression_list();
            } else if (at(PreprocessingOpOrPunc::LeftBrace)) {
                if (!list_initialization_missing())
                    braced_init_list();
            } else if (!at(PreprocessingOpOrPunc::RightBracket)) {
                /* (analysis reports the subscript of nothing, with the operand's
                   own errors) */
                expression();
            }
            if (failed())
                return 0;
            if (!accept(PreprocessingOpOrPunc::RightBracket))
                return expected("']' to close the subscript", "expr.sub");
        } else if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
            if (!parenthesized_expression_list(
                    "')' to close the expression-list", "expr.call"))
                return 0;
        } else if (at(PreprocessingOpOrPunc::Dot) ||
                   at(PreprocessingOpOrPunc::Arrow)) {
            add_token();
            id_expression(true);
            if (failed())
                return 0;
        } else if (at(PreprocessingOpOrPunc::PlusPlus) ||
                   at(PreprocessingOpOrPunc::MinusMinus)) {
            add_token();
        } else {
            break;
        }
        n = finish_node(SyntaxKind::PostfixExpression, mark, first,
                        SyntaxFacts().with(SyntaxFact::Call, call));
    }
    return n;
}

/*
 *     expression-list:
 *         initializer-list
 */
NodeIndex Parser::expression_list()
{
    return initializer_list(false);
}

bool Parser::parenthesized_expression_list(const char *what,
                                           const char *subclause)
{
    add_token(); /* ( */
    if (!at(PreprocessingOpOrPunc::RightParenthesis)) {
        expression_list();
        if (failed())
            return false;
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis)) {
        expected(what, subclause);
        return false;
    }
    return true;
}

} // namespace cplusplus

} // extern "C++"
