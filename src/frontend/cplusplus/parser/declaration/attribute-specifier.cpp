/*
 * attribute-specifier.cpp: [dcl.attr.grammar] Attribute syntax and semantics,
 * with the argument rules of the standard attributes ([dcl.attr.depend] to
 * [dcl.attr.nouniqueaddr]).
 *
 *     attribute-specifier-seq:
 *         attribute-specifier-seq_opt attribute-specifier
 *
 * [dcl.attr.grammar]/5: an attribute-specifier-seq appertains to what its
 * syntactic context says; whether an attribute may apply to that is a
 * semantic rule, not checked here.
 */
module;

#include <stddef.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {
#include "attribute-names.h"

namespace cplusplus
{
namespace
{

const char *closing_spelling(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::RightParenthesis:
        return "')'";
    case PreprocessingOpOrPunc::RightBracket:
        return "']'";
    default:
        return "'}'";
    }
}

/*
 * [impl.clang] The attributes the parser passes over wherever they are,
 * since they say nothing about what is generated and analysis has no rule
 * that looks at them: beside the thread-safety attributes, clang's
 * lifetime annotations, annotate (metadata for tools in LLVM's IR),
 * nomerge, unsafe_buffer_usage and gsl::Owner and gsl::Pointer (analyses),
 * and hints about optimization.
 */
static constexpr const char *ignored_by_the_parser[] = {
    "coro_lifetimebound", "coro_disable_lifetimebound", "lifetime_capture_by",
    "lifetime_capture_by_this", "annotate", "annotate_type",
    /* -Wunsafe-buffer-usage */
    "unsafe_buffer_usage", "nomerge", "cold", "hot"};

/* (`checked`: -Wthread-safety reads the attributes it has) */
bool parser_ignores(const char *name, size_t length, bool checked)
{
    return one_of(name, length, ignored_by_the_parser) ||
           (!checked && one_of(name, length, thread_safety));
}

} // namespace

/* [impl.clang] an annotate attribute whose arguments have a rule to be asked:
   its string alone or with literals, each a constant expression, has none */
bool Parser::at_annotation(unsigned ahead, std::string_view name)
{
    if (name != "annotate")
        return false;
    if (!at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 1))
        return true;
    unsigned after = group_end(ahead + 1);
    bool literals = after > ahead + 3;
    for (unsigned k = ahead + 2; k + 1 < after; k++)
        literals = literals && (at(PreprocessingOpOrPunc::Comma, k) ||
                                peek(k).kind == TokenKind::Literal);
    return !literals;
}

bool Parser::at_annotation(unsigned ahead)
{
    OwnedBuffer spelling;
    tokens.spelling(position + ahead, spelling.get());
    const char *name = {};
    size_t length = 0;
    attribute_name(spelling, &name, &length);
    return at_annotation(ahead, {name, length});
}

/* [impl.clang] a thread-safety attribute of __attribute__ with arguments,
   which name declarations */
bool Parser::at_named_lock(unsigned ahead, std::string_view name)
{
    if (!at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 1) ||
        at(PreprocessingOpOrPunc::RightParenthesis, ahead + 2))
        return false;
    return name != "capability" && name != "lockable" &&
           one_of(name.data(), name.size(), thread_safety);
}

/*
 * [impl.clang] Whether the standard-syntax attribute-specifier at the
 * position is of
 * attributes the parser passes over only: parser_ignores' as clang:: or
 * gnu:: names, and those clang does not know ([dcl.attr.grammar]/6: "the
 * behavior is implementation-defined"; clang's: ignored, with a warning).
 * The standard's attributes are kept for their rules, and musttail, which
 * is never ignored.
 */
bool Parser::at_ignored_attribute_specifier()
{
    if (!at(PreprocessingOpOrPunc::LeftBracket) ||
        !at(PreprocessingOpOrPunc::LeftBracket, 1))
        return false;
    unsigned i = 2;
    /* [dcl.attr.grammar]/3: an attribute-using-prefix is each one's
       attribute-namespace */
    OwnedBuffer prefix;
    const char *using_ = "";
    size_t using_length = 0;
    if (at(StandardKeyword::Using, 2)) {
        if (!at_attribute_identifier(3) || !at(PreprocessingOpOrPunc::Colon, 4))
            return false;
        tokens.spelling(position + 3, prefix.get());
        attribute_name(prefix, &using_, &using_length);
        i = 5;
    }
    bool any = false;
    bool unread = false;
    while (at_attribute_identifier(i)) {
        OwnedBuffer first, second;
        tokens.spelling(position + i, first.get());
        const char *ns = using_, *name = "";
        size_t ns_length = using_length, length = 0;
        attribute_name(first, &name, &length);
        if (at(PreprocessingOpOrPunc::ColonColon, i + 1)) {
            if (!at_attribute_identifier(i + 2))
                return false;
            ns = name;
            ns_length = length;
            i += 2;
            tokens.spelling(position + i, second.get());
            attribute_name(second, &name, &length);
        }
        bool vendor = ns_length && (name_is(ns, ns_length, "clang") ||
                                    name_is(ns, ns_length, "_Clang") ||
                                    name_is(ns, ns_length, "gnu"));
        bool ignored =
            vendor &&
            parser_ignores(name, length, tokens.files.behavior.thread_safety) &&
            !at_annotation(i, {name, length});
        if (!ignored && ns_length && name_is(ns, ns_length, "gsl"))
            ignored = name_is(name, length, "Owner") ||
                      name_is(name, length, "Pointer");
        /* (analysis has rules for them: gnu_attribute_analysed) */
        bool shared = vendor && (name_is(name, length, "dllimport") ||
                                 name_is(name, length, "dllexport"));
        if (!ignored && !shared && !name_is(name, length, "musttail") &&
            !(!ns_length && find_standard_attribute(name, length)))
            ignored = !cpp_attribute_value(tokens.files.behavior, ns, ns_length,
                                           name, length);
        if (!ignored)
            return false;
        any = true;
        i++;
        if (at(PreprocessingOpOrPunc::LeftParenthesis, i)) {
            unsigned after = group_end(i);
            if (after <= i + 1)
                return false;
            /* [impl.clang]: unsafe_buffer_usage takes no arguments */
            unread = unread || name_is(name, length, "unsafe_buffer_usage");
            i = after;
        }
        if (!at(PreprocessingOpOrPunc::Comma, i))
            break;
        while (at(PreprocessingOpOrPunc::Comma, i))
            i++;
    }
    any = any && at(PreprocessingOpOrPunc::RightBracket, i) &&
          at(PreprocessingOpOrPunc::RightBracket, i + 1);
    if (any && unread)
        unread_attributes.append_unique(position);
    return any;
}

/* [impl.clang] such an attribute-specifier before a name: clang takes it
   among the decl-specifiers before the type's name
   (inline [[clang::annotate_type("x")]] C f();), not before a keyword */
bool Parser::at_ignored_attributes_before_name()
{
    if (!at_ignored_attribute_specifier())
        return false;
    unsigned after = attribute_specifier_seq_end(0);
    return at_identifier(after) || at(PreprocessingOpOrPunc::ColonColon, after);
}

/* [ext:gnu_attributes]: whether analysis is to see the attribute `name`:
   clang's of this target, also where __has_attribute answers no here
   (musttail, preserve_most); dllimport and dllexport, which are Windows' and
   what follows its object model; GCC's noipa, which has a rule;
   WebAssembly's names, which it warns of on the others */
static bool
gnu_attribute_analysed(const ImplementationDefinedBehavior &behavior,
                       const char *name, size_t length)
{
    std::string_view given(name, length);
    return given == "dllimport" || given == "dllexport" || given == "noipa" ||
           given == "export_name" || given == "import_module" ||
           given == "import_name" ||
           gnu_attribute_known_to_clang(behavior, name, length);
}

/* [ext:gnu_attributes] the same for __attribute__ ( ( ... ) ):
   parser_ignores' names, and unknown ones */
bool Parser::at_ignored_gnu_attribute_specifier()
{
    if (extension_keyword_of(peek(0)) != ExtensionKeyword::Attribute ||
        !at(PreprocessingOpOrPunc::LeftParenthesis, 1) ||
        !at(PreprocessingOpOrPunc::LeftParenthesis, 2))
        return false;
    unsigned i = 3;
    bool any = false;
    while (at_attribute_identifier(i)) {
        OwnedBuffer spelling;
        tokens.spelling(position + i, spelling.get());
        const char *name = {};
        size_t length = 0;
        attribute_name(spelling, &name, &length);
        if (at_annotation(i, {name, length}) ||
            at_named_lock(i, {name, length}) ||
            (!parser_ignores(name, length,
                             tokens.files.behavior.thread_safety) &&
             gnu_attribute_analysed(tokens.files.behavior, name, length)))
            return false;
        any = true;
        i++;
        if (at(PreprocessingOpOrPunc::LeftParenthesis, i)) {
            unsigned after = group_end(i);
            if (after <= i + 1)
                return false;
            i = after;
        }
        if (!at(PreprocessingOpOrPunc::Comma, i))
            break;
        while (at(PreprocessingOpOrPunc::Comma, i))
            i++;
    }
    return any && at(PreprocessingOpOrPunc::RightParenthesis, i) &&
           at(PreprocessingOpOrPunc::RightParenthesis, i + 1);
}

/*
 *     attribute-specifier:
 *         [ [ attribute-using-prefix_opt attribute-list ] ]
 *         alignment-specifier
 */
bool Parser::at_attribute_specifier(unsigned ahead)
{
    return (at(PreprocessingOpOrPunc::LeftBracket, ahead) &&
            at(PreprocessingOpOrPunc::LeftBracket, ahead + 1)) ||
           at(StandardKeyword::Alignas, ahead) ||
           at_gnu_attribute(ahead); /* [ext.gnu] */
}

unsigned Parser::attribute_specifier_seq_end(unsigned ahead)
{
    while (at_attribute_specifier(ahead)) {
        unsigned i = ahead;
        if (at(StandardKeyword::Alignas, i) || at_gnu_attribute(i))
            i++;
        if (closing_bracket(peek(i)) == PreprocessingOpOrPunc::Count)
            return ahead;
        unsigned depth = 0;
        for (;; i++) {
            const Token &t = peek(i);
            if (t.kind == TokenKind::EndOfFile)
                return ahead;
            if (closing_bracket(t) != PreprocessingOpOrPunc::Count)
                depth++;
            else if (is_closing_bracket(t) && !--depth)
                break;
        }
        ahead = i + 1;
    }
    return ahead;
}

/*
 * attribute-specifier-seq_opt.  [dcl.attr.likelihood]/1: "The
 * attribute-token likely shall not appear in an attribute-specifier-seq
 * that contains the attribute-token unlikely."
 *
 * [dcl.attr.grammar]/5: "If an attribute-specifier-seq that appertains to
 * some entity or statement contains an attribute or alignment-specifier
 * that is not allowed to apply to that entity or statement, the program is
 * ill-formed."  Where the seq appertains to a type (after a
 * decl-specifier-seq, a ptr-operator, an array's ']' or
 * parameters-and-qualifiers: [dcl.spec]/1, [dcl.ptr]/1, [dcl.array]/3,
 * [dcl.fct]/1), none of the standard's attributes may: each subclause
 * names what its attribute applies to, and no type is among them; nor may
 * an alignment-specifier ([dcl.align]/1: "a variable or ... a class data
 * member", and a class or enumeration).
 */
NodeIndex Parser::attribute_specifier_seq(bool appertains_to_type)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    AttributeFacts facts;
    unsigned count = 0;
    NodeIndex last = 0;
    bool gnu = false;
    while (at_attribute_specifier()) {
        TokenIndex at = position;
        bool both = facts.likely && facts.unlikely;
        /* [ext.gnu] clang: where standard_attributes_first, the standard's
           attribute-specifiers come before GCC's ("an attribute list
           cannot appear here") */
        if (gnu && standard_attributes_first && at_attribute_specifier() &&
            !at_gnu_attribute() && !this->at(StandardKeyword::Alignas))
            return violates("the standard's attribute-specifiers before "
                            "GCC's",
                            "ext.gnu", at);
        gnu |= at_gnu_attribute();
        NodeIndex specifier = attribute_specifier(facts);
        if (failed())
            return 0;
        if (facts.likely && facts.unlikely && !both)
            return violates("likely and unlikely not in the same "
                            "attribute-specifier-seq",
                            "dcl.attr.likelihood", at);
        if (specifier) {
            last = specifier;
            count++;
        }
    }
    if (appertains_to_type && facts.standard)
        return violates("this attribute does not apply to a type",
                        facts.standard_subclause, facts.standard_at);
    if (count < 2)
        return last; /* one attribute-specifier passes through */
    return finish_node(SyntaxKind::AttributeSpecifierSeq, mark, first);
}

/*
 *     alignment-specifier:
 *         alignas ( type-id ..._opt )
 *         alignas ( constant-expression ..._opt )
 *
 *     attribute-using-prefix:
 *         using attribute-namespace :
 *
 *     attribute-list:
 *         attribute_opt
 *         attribute-list , attribute_opt
 *         attribute ...
 *         attribute-list , attribute ...
 *
 * Which of type-id and constant-expression an alignment-specifier holds is
 * [dcl.ambig.res]/2's rule: a type-id when the tokens can be one.
 * [dcl.attr.grammar]/2: "If an attribute-specifier contains an
 * attribute-using-prefix, the attribute-list following that
 * attribute-using-prefix shall not contain an attribute-scoped-token".
 */
NodeIndex Parser::attribute_specifier(AttributeFacts &facts)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at_gnu_attribute())
        return gnu_attribute_specifier(); /* [ext.gnu] */
    if (at_gnu_scoped_attributes())
        return gnu_scoped_attribute_specifier(); /* [ext.gnu] */
    bool ignored = at_ignored_attribute_specifier();
    if (at(StandardKeyword::Alignas)) {
        if (!facts.standard) {
            facts.standard = true;
            facts.standard_at = position;
            facts.standard_subclause = "dcl.align";
        }
        add_token();
        if (!at(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' after alignas", "dcl.align");
        if (at(PreprocessingOpOrPunc::Ellipsis, group_end(0) - 2)) {
            TentativeParse attempt(*this);
            add_token(); /* ( */
            type_id();
            if (!failed() && accept(PreprocessingOpOrPunc::Ellipsis) &&
                accept(PreprocessingOpOrPunc::RightParenthesis)) {
                attempt.commit();
                return finish_node(SyntaxKind::AlignmentSpecifier, mark, first);
            }
        }
        if (!parenthesized_type_id(false)) {
            if (failed())
                return 0;
            add_token();
            constant_expression();
            if (failed())
                return 0;
            (void)accept(PreprocessingOpOrPunc::Ellipsis);
            if (!accept(PreprocessingOpOrPunc::RightParenthesis))
                return expected("')' to close the alignment-specifier",
                                "dcl.align");
        }
        return finish_node(SyntaxKind::AlignmentSpecifier, mark, first);
    }
    add_token(); /* [ */
    add_token(); /* [ */
    bool using_prefix = false;
    if (at(StandardKeyword::Using)) {
        size_t prefix_mark = begin_node();
        TokenIndex prefix_first = position;
        add_token();
        if (!at_attribute_identifier())
            return expected("an attribute-namespace after 'using'",
                            "dcl.attr.grammar");
        add_token();
        if (!accept(PreprocessingOpOrPunc::Colon))
            return expected("':' after the attribute-namespace",
                            "dcl.attr.grammar");
        finish_node(SyntaxKind::AttributeUsingPrefix, prefix_mark,
                    prefix_first);
        using_prefix = true;
    }
    size_t list_mark = begin_node();
    TokenIndex list_first = position;
    bool list = false;
    for (;;) {
        if (at_attribute_identifier()) {
            attribute(using_prefix, facts);
            if (failed())
                return 0;
            if (at(PreprocessingOpOrPunc::Ellipsis))
                /* [dcl.attr.grammar]/4: "In an attribute-list, an ellipsis
                   may appear only if that attribute's specification permits
                   it": none of the standard's does, nor do the attributes
                   this implementation recognizes */
                return violates("an ellipsis only after an attribute whose "
                                "specification permits it",
                                "dcl.attr.grammar", position);
        } else if (!at(PreprocessingOpOrPunc::Comma) &&
                   !at(PreprocessingOpOrPunc::RightBracket)) {
            return expected("an attribute", "dcl.attr.grammar");
        }
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
        list = true;
    }
    if (list)
        finish_node(SyntaxKind::AttributeList, list_mark, list_first);
    if (!accept(PreprocessingOpOrPunc::RightBracket) ||
        !accept(PreprocessingOpOrPunc::RightBracket))
        return expected("']]' to end the attribute-specifier",
                        "dcl.attr.grammar");
    if (ignored) {
        /* its tokens are the enclosing construct's, in no node */
        pending.resize(mark);
        return 0;
    }
    return finish_node(SyntaxKind::AttributeSpecifier, mark, first);
}

/*
 * [dcl.attr.grammar]/4: "If a keyword ([lex.key]) or an alternative token
 * ([lex.digraph]) that satisfies the syntactic requirements of an
 * identifier ([lex.name]) is contained in an attribute-token, it is
 * considered an identifier."
 */
bool Parser::at_attribute_identifier(unsigned ahead)
{
    const Token &t = peek(ahead);
    if (t.kind == TokenKind::Identifier)
        return true;
    if (t.kind != TokenKind::Keyword && t.kind != TokenKind::Literal &&
        t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    OwnedBuffer spelling;
    tokens.spelling(position + ahead, spelling.get());
    const char *s = spelling.data();
    size_t n = spelling.size();
    if (!n || !is_nondigit(static_cast<unsigned char>(s[0])))
        return false;
    for (size_t i = 1; i < n; i++)
        if (!is_nondigit(static_cast<unsigned char>(s[i])) &&
            !is_digit(static_cast<unsigned char>(s[i])))
            return false;
    return true;
}

/*
 *     attribute:
 *         attribute-token attribute-argument-clause_opt
 *
 *     attribute-token:
 *         identifier
 *         attribute-scoped-token
 *
 *     attribute-scoped-token:
 *         attribute-namespace :: identifier
 *
 *     attribute-namespace:
 *         identifier
 *
 *     attribute-argument-clause:
 *         ( balanced-token-seq_opt )
 *
 * [dcl.attr.grammar]/4: "The attribute-token determines additional
 * requirements on the attribute-argument-clause (if any)": the standard's
 * attribute-tokens' are checked here.  An attribute-token with an
 * attribute-using-prefix is scoped ([dcl.attr.grammar]/2), so none of them.
 */
NodeIndex Parser::attribute(bool using_prefix, AttributeFacts &facts)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    Optional<const StandardAttribute &> standard;
    if (at(PreprocessingOpOrPunc::ColonColon, 1)) {
        if (using_prefix)
            return violates("no attribute-scoped-token after an "
                            "attribute-using-prefix",
                            "dcl.attr.grammar", position);
        add_token();
        add_token();
        if (!at_attribute_identifier())
            return expected("an identifier after '::'", "dcl.attr.grammar");
        add_token();
        finish_node(SyntaxKind::AttributeScopedToken, mark, first);
    } else {
        if (!using_prefix) {
            OwnedBuffer spelling;
            tokens.spelling(position, spelling.get());
            standard =
                find_standard_attribute(spelling.data(), spelling.size());
            if (standard && !strcmp(standard->token, "likely"))
                facts.likely = true;
            if (standard && !strcmp(standard->token, "unlikely"))
                facts.unlikely = true;
            if (standard && !facts.standard) {
                facts.standard = true;
                facts.standard_at = position;
                facts.standard_subclause = standard->subclause;
            }
        }
        add_token();
    }
    if (!at(PreprocessingOpOrPunc::LeftParenthesis))
        return 0; /* the attribute-token alone passes through */
    TokenIndex clause = position;
    size_t clause_mark = begin_node();
    add_token();
    TokenIndex arguments = position;
    /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume, which
       clang has in C++11 on): the attribute-argument-clause of assume is
       ( conditional-expression ), not a balanced-token-seq; an
       assignment-expression is read, as clang's parser does */
    OwnedBuffer name_spelling;
    tokens.spelling(arguments - 2, name_spelling.get());
    const char *attribute_text = {};
    size_t attribute_length = 0;
    attribute_name(name_spelling, &attribute_text, &attribute_length);
    if (name_is(attribute_text, attribute_length, "assume") &&
        !at(PreprocessingOpOrPunc::RightParenthesis))
        assignment_expression();
    else
        balanced_token_seq(PreprocessingOpOrPunc::RightParenthesis);
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the attribute-argument-clause",
                        "dcl.attr.grammar");
    finish_node(SyntaxKind::AttributeArgumentClause, clause_mark, clause);
    if (standard && standard->arguments == StandardArguments::None)
        return violates("no attribute-argument-clause for this attribute",
                        standard->subclause, clause);
    if (standard && standard->arguments == StandardArguments::StringLiteral &&
        !(tokens[arguments].literal == LiteralKind::StringLiteral &&
          is_operator(tokens[arguments + 1],
                      PreprocessingOpOrPunc::RightParenthesis)))
        return violates("an attribute-argument-clause of the form ( "
                        "string-literal )",
                        standard->subclause, arguments);
    return finish_node(SyntaxKind::Attribute, mark, first);
}

/*
 *     balanced-token-seq:
 *         balanced-token
 *         balanced-token-seq balanced-token
 *
 *     balanced-token:
 *         ( balanced-token-seq_opt )
 *         [ balanced-token-seq_opt ]
 *         { balanced-token-seq_opt }
 *         any token other than a parenthesis, a bracket, or a brace
 *
 * Up to (not including) closing; nothing when it is there at once.  A
 * token passes through; a bracketed balanced-token is a node.
 */
NodeIndex Parser::balanced_token_seq(PreprocessingOpOrPunc closing)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    NodeIndex last = 0;
    while (!at(closing)) {
        const Token &t = peek();
        if (at_end())
            return expected(closing_spelling(closing), "dcl.attr.grammar");
        PreprocessingOpOrPunc inner = closing_bracket(t);
        if (inner != PreprocessingOpOrPunc::Count) {
            size_t group_mark = begin_node();
            TokenIndex group_first = position;
            add_token();
            balanced_token_seq(inner);
            if (failed())
                return 0;
            if (!accept(inner))
                return expected(closing_spelling(inner), "dcl.attr.grammar");
            last =
                finish_node(SyntaxKind::BalancedToken, group_mark, group_first);
        } else if (is_closing_bracket(t)) {
            return expected(closing_spelling(closing), "dcl.attr.grammar");
        } else {
            add_token();
            last = 0;
        }
        count++;
    }
    if (count < 2)
        return last;
    return finish_node(SyntaxKind::BalancedTokenSeq, mark, first);
}

/*
 * [dcl.attr.grammar]/7: "Two consecutive left square bracket tokens shall
 * appear only when introducing an attribute-specifier or within the
 * balanced-token-seq of an attribute-argument-clause."
 */
NodeIndex Parser::misplaced_attribute_brackets()
{
    return violates("'[[' only where an attribute-specifier can be",
                    "dcl.attr.grammar", position);
}

} // namespace cplusplus

} // extern "C++"
