/*
 * attribute.cpp: [ext:gnu_attributes] GCC's attribute syntax (GCC manual
 * 6.39, Attribute Syntax), which clang accepts as GCC does:
 *
 *     gnu-attribute-specifier:
 *         __attribute__ ( ( gnu-attribute-list ) )
 *
 *     gnu-attribute-specifier-seq:
 *         gnu-attribute-specifier-seq_opt gnu-attribute-specifier
 *
 *     gnu-attribute-list:
 *         gnu-attribute_opt
 *         gnu-attribute-list , gnu-attribute_opt
 *
 *     gnu-attribute:
 *         identifier
 *         identifier ( gnu-attribute-arguments_opt )
 *
 *     gnu-attribute-arguments:
 *         identifier
 *         identifier , expression-list
 *         expression-list
 *
 * An attribute's identifier may be a keyword, as an attribute-token's
 * ([dcl.attr.grammar]/5).  Where it goes:
 *
 *     attribute-specifier:
 *         gnu-attribute-specifier
 *
 *     decl-specifier:
 *         gnu-attribute-specifier
 *
 *     declarator:
 *         ptr-declarator gnu-attribute-specifier-seq
 *         noptr-declarator parameters-and-qualifiers trailing-return-type gnu-attribute-specifier-seq
 *
 *     named-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt identifier gnu-attribute-specifier-seq { namespace-body }
 *
 *     unnamed-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt gnu-attribute-specifier-seq { namespace-body }
 *
 * "An attribute specifier list may appear as part of a struct, union or
 * enum specifier", "immediately before a declarator", "immediately before
 * the comma, = or semicolon terminating the declaration of an identifier
 * other than a function definition", and among the declaration specifiers.
 * The places the standard has for an attribute-specifier-seq take this
 * one too (at_attribute_specifier); the others are entered from their
 * production: gnu_attributes_after_declarator, decl_specifier_seq,
 * namespace_definition.
 *
 * ("The parameters ... can be: an identifier ... ; an identifier followed
 * by a comma and a non-empty comma-separated list of expressions ... ; a
 * possibly empty comma-separated list of expressions.")  What an attribute
 * means, and which of them it takes, is not grammar.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

bool Parser::at_gnu_attribute(unsigned ahead)
{
    /* [ext:microsoft_declspec] clang takes __declspec where an
       attribute-specifier goes */
    ExtensionKeyword k = extension_keyword_of(peek(ahead));
    return k == ExtensionKeyword::Attribute ||
           k == ExtensionKeyword::Declspec ||
           k == ExtensionKeyword::CallingConvention ||
           k == ExtensionKeyword::Noreturn;
}

NodeIndex Parser::gnu_attribute_specifier()
{
    if (at(ExtensionKeyword::Declspec))
        return microsoft_declspec();
    if (at(ExtensionKeyword::CallingConvention) ||
        at(ExtensionKeyword::Noreturn)) {
        /* [ext:microsoft_calling_convention], [ext:clang_c11_keywords] the
           keyword is the attribute */
        size_t specifier_mark = begin_node(), attribute_mark = begin_node();
        TokenIndex keyword = position;
        add_token();
        finish_node(SyntaxKind::GnuAttribute, attribute_mark, keyword);
        return finish_node(SyntaxKind::GnuAttributeSpecifier, specifier_mark,
                           keyword);
    }
    size_t mark = begin_node();
    TokenIndex first = position;
    bool ignored = at_ignored_gnu_attribute_specifier();
    add_token(); /* __attribute__ */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis) ||
        !accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'((' after __attribute__", "ext.gnu");
    size_t list_mark = begin_node();
    TokenIndex list_first = position;
    unsigned count = 0;
    for (;;) {
        if (at_attribute_identifier()) {
            gnu_attribute();
            if (failed())
                return 0;
        } else if (!at(PreprocessingOpOrPunc::Comma) &&
                   !at(PreprocessingOpOrPunc::RightParenthesis)) {
            return expected("an attribute", "ext.gnu");
        }
        count++;
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
    }
    if (count > 1)
        finish_node(SyntaxKind::GnuAttributeList, list_mark, list_first);
    if (!accept(PreprocessingOpOrPunc::RightParenthesis) ||
        !accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("'))' to end the attribute-specifier", "ext.gnu");
    if (ignored) {
        /* (attribute-specifier.cpp) */
        pending.resize(mark);
        return 0;
    }
    return finish_node(SyntaxKind::GnuAttributeSpecifier, mark, first);
}

/*
 * [ext:gnu_attributes]
 *
 *     gnu-attribute:
 *         identifier
 *         identifier ( gnu-attribute-arguments_opt )
 *
 * An identifier alone is its token in the list; with arguments it is a node.
 */
NodeIndex Parser::gnu_attribute()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool availability = at_availability();
    add_token();
    if (!at(PreprocessingOpOrPunc::LeftParenthesis))
        return 0;
    add_token();
    FlagSet greater(greater_is_operator, true);
    bool more = !availability && !at(PreprocessingOpOrPunc::RightParenthesis);
    if (availability) {
        clang_availability_arguments();
        if (failed())
            return 0;
    }
    if (more && at_attribute_identifier() &&
        (at(PreprocessingOpOrPunc::Comma, 1) ||
         at(PreprocessingOpOrPunc::RightParenthesis, 1))) {
        add_token();
        more = accept(PreprocessingOpOrPunc::Comma);
    }
    if (more) {
        expression_list();
        if (failed())
            return 0;
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the attribute's parameters", "ext.gnu");
    return finish_node(SyntaxKind::GnuAttribute, mark, first);
}

/*
 * [ext:gnu_attributes] [dcl.attr.grammar]/6: "For an attribute-token
 * (including an attribute-scoped-token) not specified in this document, the
 * behavior is implementation-defined": GCC and clang give gnu::NAME (and
 * __gnu__::NAME) the meaning of __attribute__((NAME)).  An
 * attribute-specifier with such a token that changes what vcc generates is
 * parsed as a gnu-attribute-specifier, so that it has that meaning wherever
 * the __attribute__ form does:
 *
 *     gnu-attribute-specifier:
 *         [ [ attribute-using-prefix_opt gnu-scoped-attribute-list ] ]
 *
 *     gnu-scoped-attribute-list:
 *         gnu-scoped-attribute_opt
 *         gnu-scoped-attribute-list , gnu-scoped-attribute_opt
 *
 *     gnu-scoped-attribute:
 *         attribute
 *         attribute-namespace :: gnu-attribute
 *         gnu-attribute
 *
 * gnu-attribute alone is the form under the prefix "using gnu :"
 * ([dcl.attr.grammar]/3), attribute the others of the list.  The attributes
 * that change nothing (attribute_without_effect, noreturn) and the
 * statements' (fallthrough, musttail) do not make a specifier one: the
 * standard syntax's rules have them.
 */
bool Parser::at_gnu_scoped_attributes()
{
    if (!at(PreprocessingOpOrPunc::LeftBracket) ||
        !at(PreprocessingOpOrPunc::LeftBracket, 1))
        return false;
    unsigned i = 2;
    bool prefix = false;
    if (at(StandardKeyword::Using, i)) {
        prefix = is_gnu_namespace(i + 1);
        if (!prefix)
            return false;
        i += 3; /* using gnu : */
    }
    while (at_attribute_identifier(i)) {
        bool gnu = prefix;
        if (at(PreprocessingOpOrPunc::ColonColon, i + 1)) {
            gnu = has_gnu_meaning(i, i + 2);
            i += 2;
        }
        if (gnu && (gnu_attribute_has_effect(i) || at_annotation(i)))
            return true;
        i++;
        if (at(PreprocessingOpOrPunc::LeftParenthesis, i))
            i += group_end(i) - i;
        if (!at(PreprocessingOpOrPunc::Comma, i))
            return false;
        while (at(PreprocessingOpOrPunc::Comma, i))
            i++;
    }
    return false;
}

NodeIndex Parser::gnu_scoped_attribute_specifier()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* [ */
    add_token(); /* [ */
    bool prefix = at(StandardKeyword::Using);
    if (prefix) {
        size_t prefix_mark = begin_node();
        TokenIndex prefix_first = position;
        add_token();
        add_token();
        if (!accept(PreprocessingOpOrPunc::Colon))
            return expected("':' after the attribute-namespace",
                            "dcl.attr.grammar");
        finish_node(SyntaxKind::AttributeUsingPrefix, prefix_mark,
                    prefix_first);
    }
    AttributeFacts facts;
    for (;;) {
        if (at_attribute_identifier()) {
            bool scoped = at(PreprocessingOpOrPunc::ColonColon, 1);
            unsigned name = 0;
            if (scoped)
                name = 2;
            bool gnu = prefix && !scoped;
            if (scoped)
                gnu = has_gnu_meaning(0, name);
            if (gnu && at_attribute_identifier(name) &&
                (gnu_attribute_known(name) || at_annotation(name))) {
                if (scoped) {
                    add_token();
                    add_token();
                }
                gnu_attribute();
            } else {
                attribute(prefix, facts);
            }
            if (failed())
                return 0;
        } else if (!at(PreprocessingOpOrPunc::Comma) &&
                   !at(PreprocessingOpOrPunc::RightBracket)) {
            return expected("an attribute", "dcl.attr.grammar");
        }
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
    }
    if (!accept(PreprocessingOpOrPunc::RightBracket) ||
        !accept(PreprocessingOpOrPunc::RightBracket))
        return expected("']]' to end the attribute-specifier",
                        "dcl.attr.grammar");
    return finish_node(SyntaxKind::GnuAttributeSpecifier, mark, first);
}

/*
 * [ext:microsoft_declspec]
 *
 *     microsoft-declspec:
 *         __declspec ( gnu-attribute-list )
 *     attribute-specifier:
 *         microsoft-declspec
 *     decl-specifier:
 *         microsoft-declspec
 *
 * clang's ParseMicrosoftDeclSpecs: the attributes are separated by white
 * space (commas are skipped); each is an identifier, with an
 * expression-list in parentheses.  The node is a gnu-attribute-specifier
 * whose first token is the keyword __declspec (extension_keyword::declspec),
 * so the analysis of the attributes (gnu_attribute_rules) is shared.
 */
NodeIndex Parser::microsoft_declspec()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __declspec */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __declspec", "ext.gnu");
    while (!at(PreprocessingOpOrPunc::RightParenthesis)) {
        if (accept(PreprocessingOpOrPunc::Comma))
            continue;
        if (!at_attribute_identifier())
            return expected("an attribute", "ext.gnu");
        size_t attribute_mark = begin_node();
        TokenIndex attribute_first = position;
        add_token();
        if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
            add_token();
            FlagSet greater(greater_is_operator, true);
            if (!at(PreprocessingOpOrPunc::RightParenthesis)) {
                expression_list();
                if (failed())
                    return 0;
            }
            if (!accept(PreprocessingOpOrPunc::RightParenthesis))
                return expected("')' to end the attribute's parameters",
                                "ext.gnu");
            finish_node(SyntaxKind::GnuAttribute, attribute_mark,
                        attribute_first);
        }
    }
    add_token(); /* ) */
    return finish_node(SyntaxKind::GnuAttributeSpecifier, mark, first);
}

/* attribute-specifier ... in the places only GCC's syntax has: 0 when
   there is none */
NodeIndex Parser::gnu_attributes_opt()
{
    NodeIndex last = 0;
    while (at_gnu_attribute()) {
        last = gnu_attribute_specifier();
        if (failed())
            return 0;
    }
    return last;
}

/* whether the token ahead is the attribute-namespace gnu or __gnu__ */
bool Parser::is_gnu_namespace(unsigned ahead)
{
    OwnedBuffer spelling;
    size_t n = tokens.spelling(position + ahead, spelling.get());
    return (n == 3 && !memcmp(spelling.data(), "gnu", 3)) ||
           (n == 7 && !memcmp(spelling.data(), "__gnu__", 7));
}

/* [dcl.attr.grammar]/6: whether the attribute-scoped-token of the tokens
   ahead has the meaning of __attribute__ of its name: a gnu:: one, and
   clang's always_inline, noinline, exclude_from_explicit_instantiation,
   require_constant_initialization and annotate by clang:: too (the third is
   how a newer libc++ spells it, the fourth LLVM's
   LLVM_REQUIRE_CONSTANT_INITIALIZATION) */
bool Parser::has_gnu_meaning(unsigned scope, unsigned name)
{
    if (is_gnu_namespace(scope))
        return true;
    OwnedBuffer space, spelling;
    size_t n = tokens.spelling(position + scope, space.get());
    if (n != 5 || memcmp(space.data(), "clang", 5))
        return false;
    if (at_annotation(name))
        return true;
    n = tokens.spelling(position + name, spelling.get());
    static const auto clang = std::to_array<const char *const>(
        {"always_inline", "noinline", "exclude_from_explicit_instantiation",
         "require_constant_initialization"});
    for (const char *c : clang)
        if (strlen(c) == n && !memcmp(spelling.data(), c, n))
            return true;
    return false;
}

/* whether analysis has a rule for the attribute named by the token ahead */
bool Parser::gnu_attribute_known(unsigned ahead)
{
    OwnedBuffer spelling;
    size_t n = tokens.spelling(position + ahead, spelling.get());
    return gnu_attribute_has_rule(spelling.data(), n);
}

/* ... and it is not one the standard syntax's rules take already */
bool Parser::gnu_attribute_has_effect(unsigned ahead)
{
    OwnedBuffer spelling;
    size_t n = tokens.spelling(position + ahead, spelling.get());
    return gnu_attribute_rule_has_effect(spelling.data(), n);
}

/* [ext:clang_availability] the attribute at the token is clang's
   availability (or __availability__) */
bool Parser::at_availability()
{
    if (!tokens.files.behavior.has(Extension::ClangAvailability))
        return false;
    /* (by identifier number: availability or __availability__, the rule
       lookup's two spellings of it) */
    if (peek().kind != TokenKind::Identifier)
        return false;
    uint32_t id = tokens.identifier(position);
    return id == tokens.files.identifiers.intern("availability", 12) + 1 ||
           id == tokens.files.identifiers.intern("__availability__", 16) + 1;
}

/*
 * [ext:clang_availability] the arguments after availability's '(': a
 * version is a pp-number that need not be a literal
 * ([lex.ppnumber]/2: 10.12.1 converts to no token, so it is not an
 * expression).
 *
 *     attribute-specifier:
 *         __attribute__ ( ( clang-availability-attribute ) )
 *
 *     clang-availability-attribute:
 *         identifier ( identifier , clang-availability-clause-list )
 *
 * (and in any gnu-attribute-list)
 *
 *     clang-availability-clause-list:
 *         clang-availability-clause
 *         clang-availability-clause-list , clang-availability-clause
 *
 *     clang-availability-clause:
 *         identifier
 *         identifier = pp-number
 *         identifier = string-literal
 */
NodeIndex Parser::clang_availability_arguments()
{
    if (!at_identifier())
        return expected("a platform name", "ext.clang");
    add_token();
    while (accept(PreprocessingOpOrPunc::Comma)) {
        if (!at_attribute_identifier())
            return expected("an availability clause", "ext.clang");
        add_token();
        if (!accept(PreprocessingOpOrPunc::Equal))
            continue;
        if (peek().preprocessing_kind != PreprocessingTokenKind::PpNumber &&
            peek().literal != LiteralKind::StringLiteral)
            return expected("a version or a string-literal", "ext.clang");
        add_token();
    }
    return 0;
}

} // namespace cplusplus

} // extern "C++"
