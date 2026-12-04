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
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

const char *closing_spelling(preprocessing_op_or_punc op)
{
    switch (op) {
    case preprocessing_op_or_punc::RIGHT_PARENTHESIS:
        return "')'";
    case preprocessing_op_or_punc::RIGHT_BRACKET:
        return "']'";
    default:
        return "'}'";
    }
}

/*
 * The standard attributes ([dcl.attr]) and what their attribute-token
 * allows of an attribute-argument-clause.
 */
enum class standard_arguments {
    /* not one of the standard's attribute-tokens */
    not_standard,
    /* "no attribute-argument-clause shall be present" */
    none,
    /* "An attribute-argument-clause may be present and, if present, it
       shall have the form: ( string-literal )" */
    string_literal,
};

struct standard_attribute {
    const char *token;
    standard_arguments arguments;
    const char *subclause;
    /* what its subclause says it may appertain to (other: a parameter,
       typedef-name, namespace, enumerator, label) */
    AttributeSubjects subjects;
};

/* [dcl.attr.deprecated]/2, [dcl.attr.unused]/2: "a class, a typedef-name,
   a variable, a non-static data member, a function, ..., an enumeration,
   an enumerator" */
constexpr AttributeSubjects declared_entities =
    AttributeSubject::class_ | AttributeSubject::variable |
    AttributeSubject::data_member | AttributeSubject::function |
    AttributeSubject::enumeration | AttributeSubject::other;

/*
 * "It shall appear at most once in each attribute-list", which each of
 * these subclauses says in n4861, is not checked: P2156R1 (C++23) removed
 * it, and implementations apply that to every edition.
 */
constexpr standard_attribute standard_attributes[] = {
    {"carries_dependency", standard_arguments::none, "dcl.attr.depend",
     AttributeSubject::function | AttributeSubject::other},
    {"deprecated", standard_arguments::string_literal, "dcl.attr.deprecated",
     declared_entities},
    {"fallthrough", standard_arguments::none, "dcl.attr.fallthrough",
     AttributeSubject::statement},
    {"likely", standard_arguments::none, "dcl.attr.likelihood",
     AttributeSubject::statement | AttributeSubject::other},
    {"unlikely", standard_arguments::none, "dcl.attr.likelihood",
     AttributeSubject::statement | AttributeSubject::other},
    {"maybe_unused", standard_arguments::none, "dcl.attr.unused",
     declared_entities},
    {"nodiscard", standard_arguments::string_literal, "dcl.attr.nodiscard",
     AttributeSubject::function | AttributeSubject::class_ |
         AttributeSubject::enumeration},
    {"noreturn", standard_arguments::none, "dcl.attr.noreturn",
     AttributeSubject::function},
    {"no_unique_address", standard_arguments::none, "dcl.attr.nouniqueaddr",
     AttributeSubject::data_member},
};

const standard_attribute *find_standard_attribute(const char *s, size_t n)
{
    for (const standard_attribute &a : standard_attributes)
        if (strlen(a.token) == n && !memcmp(a.token, s, n))
            return &a;
    return nullptr;
}

/* an attribute-token's identifier without the __ before and after that
   implementations allow ([dcl.attr.grammar]/5 reserves them) */
void attribute_name(const owned_buffer &spelling, const char **name,
                    size_t *length)
{
    *name = spelling.data();
    *length = spelling.size();
    if (*length > 4 && (*name)[0] == '_' && (*name)[1] == '_' &&
        (*name)[*length - 1] == '_' && (*name)[*length - 2] == '_') {
        *name += 2;
        *length -= 4;
    }
}

bool name_is(const char *name, size_t length, const char *s)
{
    return strlen(s) == length && !memcmp(name, s, length);
}

template <size_t N>
bool one_of(const char *name, size_t length, const char *const (&names)[N])
{
    /* (the first character before the length: most names differ there) */
    for (const char *s : names)
        if (length && s[0] == name[0] && name_is(name, length, s))
            return true;
    return false;
}

/* the thread-safety attributes (libc++'s _LIBCPP_CAPABILITY, ...):
   checked only under -Wthread-safety, which vcc does not do */
constexpr const char *thread_safety[] = {"capability",
                                         "lockable",
                                         "scoped_lockable",
                                         "acquire_capability",
                                         "acquire_shared_capability",
                                         "release_capability",
                                         "release_shared_capability",
                                         "release_generic_capability",
                                         "try_acquire_capability",
                                         "try_acquire_shared_capability",
                                         "requires_capability",
                                         "requires_shared_capability",
                                         "no_thread_safety_analysis",
                                         "guarded_by",
                                         "pt_guarded_by",
                                         "guarded_var",
                                         "pt_guarded_var",
                                         "acquired_before",
                                         "acquired_after",
                                         "locks_excluded",
                                         "assert_capability",
                                         "assert_shared_capability",
                                         "exclusive_lock_function",
                                         "shared_lock_function",
                                         "unlock_function",
                                         "exclusive_trylock_function",
                                         "shared_trylock_function",
                                         "exclusive_locks_required",
                                         "shared_locks_required",
                                         "lock_returned",
                                         "assert_exclusive_lock",
                                         "assert_shared_lock"};

/*
 * [impl.clang] The attributes the parser passes over wherever they are,
 * since they say nothing about what is generated and analysis has no rule
 * that looks at them: beside the thread-safety attributes, clang's
 * lifetime annotations, annotate (metadata for tools in LLVM's IR),
 * nomerge, unsafe_buffer_usage and gsl::Owner and gsl::Pointer (analyses),
 * and hints about use and optimization.
 */
constexpr const char *ignored_by_the_parser[] = {
    "lifetimebound", "coro_lifetimebound", "coro_disable_lifetimebound",
    "lifetime_capture_by", "lifetime_capture_by_this", "annotate",
    "annotate_type",
    /* -Wunsafe-buffer-usage */
    "unsafe_buffer_usage", "nomerge", "unused", "warn_unused_result",
    "warn_unused", "cold", "hot"};

bool parser_ignores(const char *name, size_t length)
{
    return one_of(name, length, ignored_by_the_parser) ||
           one_of(name, length, thread_safety);
}

} // namespace

/*
 * [impl.clang] Whether the standard-syntax attribute-specifier at the
 * position is of
 * attributes the parser passes over only: parser_ignores' as clang:: or
 * gnu:: names, and those clang does not know ([dcl.attr.grammar]/6: "the
 * behavior is implementation-defined"; clang's: ignored, with a warning).
 * The standard's attributes are kept for their rules, and musttail, which
 * is never ignored.
 */
bool parser::at_ignored_attribute_specifier()
{
    if (!at(preprocessing_op_or_punc::LEFT_BRACKET) ||
        !at(preprocessing_op_or_punc::LEFT_BRACKET, 1) ||
        at(standard_keyword::using_, 2))
        return false;
    unsigned i = 2;
    bool any = false;
    while (at_attribute_identifier(i)) {
        owned_buffer first, second;
        tokens.spelling(position + i, first.get());
        const char *ns = nullptr, *name;
        size_t ns_length = 0, length;
        attribute_name(first, &name, &length);
        if (at(preprocessing_op_or_punc::COLON_COLON, i + 1)) {
            if (!at_attribute_identifier(i + 2))
                return false;
            ns = name;
            ns_length = length;
            i += 2;
            tokens.spelling(position + i, second.get());
            attribute_name(second, &name, &length);
        }
        bool vendor = ns && (name_is(ns, ns_length, "clang") ||
                             name_is(ns, ns_length, "_Clang") ||
                             name_is(ns, ns_length, "gnu"));
        bool ignored = vendor && parser_ignores(name, length);
        if (!ignored && ns && name_is(ns, ns_length, "gsl"))
            ignored = name_is(name, length, "Owner") ||
                      name_is(name, length, "Pointer");
        if (!ignored && !name_is(name, length, "musttail") &&
            !(!ns && find_standard_attribute(name, length)))
            ignored = !cpp_attribute_value(tokens.files.behavior, ns, ns_length,
                                           name, length);
        if (!ignored)
            return false;
        any = true;
        i++;
        if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS, i)) {
            unsigned after = group_end(i);
            if (after <= i + 1)
                return false;
            i = after;
        }
        if (!at(preprocessing_op_or_punc::COMMA, i))
            break;
        while (at(preprocessing_op_or_punc::COMMA, i))
            i++;
    }
    return any && at(preprocessing_op_or_punc::RIGHT_BRACKET, i) &&
           at(preprocessing_op_or_punc::RIGHT_BRACKET, i + 1);
}

/* the same for __attribute__ ( ( ... ) ): parser_ignores' names only */
bool parser::at_ignored_gnu_attribute_specifier()
{
    if (extension_keyword_of(peek(0)) != extension_keyword::attribute ||
        !at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 1) ||
        !at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 2))
        return false;
    unsigned i = 3;
    bool any = false;
    while (at_attribute_identifier(i)) {
        owned_buffer spelling;
        tokens.spelling(position + i, spelling.get());
        const char *name;
        size_t length;
        attribute_name(spelling, &name, &length);
        if (!parser_ignores(name, length))
            return false;
        any = true;
        i++;
        if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS, i)) {
            unsigned after = group_end(i);
            if (after <= i + 1)
                return false;
            i = after;
        }
        if (!at(preprocessing_op_or_punc::COMMA, i))
            break;
        while (at(preprocessing_op_or_punc::COMMA, i))
            i++;
    }
    return any && at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, i) &&
           at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, i + 1);
}

/*
 *     attribute-specifier:
 *         [ [ attribute-using-prefix_opt attribute-list ] ]
 *         alignment-specifier
 */
bool parser::at_attribute_specifier(unsigned ahead)
{
    return (at(preprocessing_op_or_punc::LEFT_BRACKET, ahead) &&
            at(preprocessing_op_or_punc::LEFT_BRACKET, ahead + 1)) ||
           at(standard_keyword::alignas_, ahead) ||
           at_gnu_attribute(ahead); /* [ext.gnu] */
}

unsigned parser::attribute_specifier_seq_end(unsigned ahead)
{
    while (at_attribute_specifier(ahead)) {
        unsigned i = ahead;
        if (at(standard_keyword::alignas_, i) || at_gnu_attribute(i))
            i++;
        if (closing_bracket(peek(i)) == preprocessing_op_or_punc::count)
            return ahead;
        unsigned depth = 0;
        for (;; i++) {
            const token &t = peek(i);
            if (t.kind == token_kind::end_of_file)
                return ahead;
            if (closing_bracket(t) != preprocessing_op_or_punc::count)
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
node_index parser::attribute_specifier_seq(bool appertains_to_type)
{
    size_t mark = begin_node();
    token_index first = position;
    attribute_facts facts;
    unsigned count = 0;
    node_index last = 0;
    bool gnu = false;
    while (at_attribute_specifier()) {
        token_index at = position;
        bool both = facts.likely && facts.unlikely;
        /* [ext.gnu] clang: where standard_attributes_first, the standard's
           attribute-specifiers come before GCC's ("an attribute list
           cannot appear here") */
        if (gnu && standard_attributes_first && at_attribute_specifier() &&
            !at_gnu_attribute() && !this->at(standard_keyword::alignas_))
            return violates("the standard's attribute-specifiers before "
                            "GCC's",
                            "ext.gnu", at);
        gnu |= at_gnu_attribute();
        node_index specifier = attribute_specifier(facts);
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
    return finish_node(syntax_kind::attribute_specifier_seq, mark, first);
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
 * [dcl.ambig.res]/2's rule: a type-id when the tokens can be one.  Its
 * ellipsis ([dcl.align]/1: "An alignment-specifier with an ellipsis is a
 * pack expansion") is P7's.
 * [dcl.attr.grammar]/2: "If an attribute-specifier contains an
 * attribute-using-prefix, the attribute-list following that
 * attribute-using-prefix shall not contain an attribute-scoped-token".
 */
node_index parser::attribute_specifier(attribute_facts &facts)
{
    size_t mark = begin_node();
    token_index first = position;
    if (at_gnu_attribute())
        return gnu_attribute_specifier(); /* [ext.gnu] */
    if (at_gnu_scoped_attributes())
        return gnu_scoped_attribute_specifier(); /* [ext.gnu] */
    bool ignored = at_ignored_attribute_specifier();
    if (at(standard_keyword::alignas_)) {
        if (!facts.standard) {
            facts.standard = true;
            facts.standard_at = position;
            facts.standard_subclause = "dcl.align";
        }
        add_token();
        if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
            return expected("'(' after alignas", "dcl.align");
        if (at(preprocessing_op_or_punc::ELLIPSIS, group_end(0) - 2))
            return beyond_this_step();
        if (!parenthesized_type_id(false)) {
            if (failed())
                return 0;
            add_token();
            constant_expression();
            if (failed())
                return 0;
            if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
                return expected("')' to close the alignment-specifier",
                                "dcl.align");
        }
        return finish_node(syntax_kind::alignment_specifier, mark, first);
    }
    add_token(); /* [ */
    add_token(); /* [ */
    bool using_prefix = false;
    if (at(standard_keyword::using_)) {
        size_t prefix_mark = begin_node();
        token_index prefix_first = position;
        add_token();
        if (!at_attribute_identifier())
            return expected("an attribute-namespace after 'using'",
                            "dcl.attr.grammar");
        add_token();
        if (!accept(preprocessing_op_or_punc::COLON))
            return expected("':' after the attribute-namespace",
                            "dcl.attr.grammar");
        finish_node(syntax_kind::attribute_using_prefix, prefix_mark,
                    prefix_first);
        using_prefix = true;
    }
    size_t list_mark = begin_node();
    token_index list_first = position;
    bool list = false;
    for (;;) {
        if (at_attribute_identifier()) {
            attribute(using_prefix, facts);
            if (failed())
                return 0;
            if (at(preprocessing_op_or_punc::ELLIPSIS))
                /* [dcl.attr.grammar]/4: "In an attribute-list, an ellipsis
                   may appear only if that attribute's specification permits
                   it": none of the standard's does, nor do the attributes
                   this implementation recognizes */
                return violates("an ellipsis only after an attribute whose "
                                "specification permits it",
                                "dcl.attr.grammar", position);
        } else if (!at(preprocessing_op_or_punc::COMMA) &&
                   !at(preprocessing_op_or_punc::RIGHT_BRACKET)) {
            return expected("an attribute", "dcl.attr.grammar");
        }
        if (!accept(preprocessing_op_or_punc::COMMA))
            break;
        list = true;
    }
    if (list)
        finish_node(syntax_kind::attribute_list, list_mark, list_first);
    if (!accept(preprocessing_op_or_punc::RIGHT_BRACKET) ||
        !accept(preprocessing_op_or_punc::RIGHT_BRACKET))
        return expected("']]' to end the attribute-specifier",
                        "dcl.attr.grammar");
    if (ignored) {
        /* its tokens are the enclosing construct's, in no node */
        pending.resize(mark);
        return 0;
    }
    return finish_node(syntax_kind::attribute_specifier, mark, first);
}

/*
 * [dcl.attr.grammar]/4: "If a keyword ([lex.key]) or an alternative token
 * ([lex.digraph]) that satisfies the syntactic requirements of an
 * identifier ([lex.name]) is contained in an attribute-token, it is
 * considered an identifier."
 */
bool parser::at_attribute_identifier(unsigned ahead)
{
    const token &t = peek(ahead);
    if (t.kind == token_kind::identifier)
        return true;
    if (t.kind != token_kind::keyword && t.kind != token_kind::literal &&
        t.kind != token_kind::operator_or_punctuator)
        return false;
    owned_buffer spelling;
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
node_index parser::attribute(bool using_prefix, attribute_facts &facts)
{
    size_t mark = begin_node();
    token_index first = position;
    const standard_attribute *standard = nullptr;
    if (at(preprocessing_op_or_punc::COLON_COLON, 1)) {
        if (using_prefix)
            return violates("no attribute-scoped-token after an "
                            "attribute-using-prefix",
                            "dcl.attr.grammar", position);
        add_token();
        add_token();
        if (!at_attribute_identifier())
            return expected("an identifier after '::'", "dcl.attr.grammar");
        add_token();
        finish_node(syntax_kind::attribute_scoped_token, mark, first);
    } else {
        if (!using_prefix) {
            owned_buffer spelling;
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
    if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return 0; /* the attribute-token alone passes through */
    token_index clause = position;
    size_t clause_mark = begin_node();
    add_token();
    token_index arguments = position;
    /* [ext:clang_later_edition_features] (C++23's dcl.attr.assume, which
       clang has in C++11 on): the attribute-argument-clause of assume is
       ( conditional-expression ), not a balanced-token-seq; an
       assignment-expression is read, as clang's parser does */
    owned_buffer name_spelling;
    tokens.spelling(arguments - 2, name_spelling.get());
    const char *attribute_text;
    size_t attribute_length;
    attribute_name(name_spelling, &attribute_text, &attribute_length);
    if (name_is(attribute_text, attribute_length, "assume") &&
        !at(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        assignment_expression();
    else
        balanced_token_seq(preprocessing_op_or_punc::RIGHT_PARENTHESIS);
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end the attribute-argument-clause",
                        "dcl.attr.grammar");
    finish_node(syntax_kind::attribute_argument_clause, clause_mark, clause);
    if (standard && standard->arguments == standard_arguments::none)
        return violates("no attribute-argument-clause for this attribute",
                        standard->subclause, clause);
    if (standard && standard->arguments == standard_arguments::string_literal &&
        !(tokens[arguments].literal == literal_kind::string_literal &&
          is_operator(tokens[arguments + 1],
                      preprocessing_op_or_punc::RIGHT_PARENTHESIS)))
        return violates("an attribute-argument-clause of the form ( "
                        "string-literal )",
                        standard->subclause, arguments);
    return finish_node(syntax_kind::attribute, mark, first);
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
node_index parser::balanced_token_seq(preprocessing_op_or_punc closing)
{
    size_t mark = begin_node();
    token_index first = position;
    unsigned count = 0;
    node_index last = 0;
    while (!at(closing)) {
        const token &t = peek();
        if (at_end())
            return expected(closing_spelling(closing), "dcl.attr.grammar");
        preprocessing_op_or_punc inner = closing_bracket(t);
        if (inner != preprocessing_op_or_punc::count) {
            size_t group_mark = begin_node();
            token_index group_first = position;
            add_token();
            balanced_token_seq(inner);
            if (failed())
                return 0;
            if (!accept(inner))
                return expected(closing_spelling(inner), "dcl.attr.grammar");
            last = finish_node(syntax_kind::balanced_token, group_mark,
                               group_first);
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
    return finish_node(syntax_kind::balanced_token_seq, mark, first);
}

/*
 * [dcl.attr.grammar]/7: "Two consecutive left square bracket tokens shall
 * appear only when introducing an attribute-specifier or within the
 * balanced-token-seq of an attribute-argument-clause."
 */
node_index parser::misplaced_attribute_brackets()
{
    return violates("'[[' only where an attribute-specifier can be",
                    "dcl.attr.grammar", position);
}

} // namespace cplusplus

namespace cplusplus
{

namespace
{

/* returns_nonnull, alloc_size, alloc_align, nonnull: promises about a
   function's parameters and result that vcc does not use; pure, const:
   that a call has no side effects, which vcc does not use */
constexpr const char *gnu_without_effect[] = {
    "nodebug",         "unused",     "deprecated",
    "returns_nonnull", "alloc_size", "alloc_align",
    "nonnull",         "pure",       "const"};

/*
 * The attributes that change nothing vcc generates or lays out: they ask
 * for a diagnostic or describe the program to a tool.  Standard:
 * maybe_unused ([dcl.attr.unused]), nodiscard ([dcl.attr.nodiscard]),
 * deprecated ([dcl.attr.deprecated]), likely and unlikely
 * ([dcl.attr.likelihood]), none of which changes the program's meaning;
 * others by [dcl.attr.grammar]/6: "For an attribute-token (including an
 * attribute-scoped-token) not specified in this document, the behavior is
 * implementation-defined", here as GCC's and clang's.  GCC's, as
 * gnu::NAME: nodebug, unused, deprecated, returns_nonnull, alloc_size,
 * alloc_align, nonnull, pure, const; clang's, as clang::NAME (also _Clang::NAME):
 * preferred_name, no_specializations, lifetimebound, availability (the names clang 23
 * knows in each namespace; another is an unknown attribute to clang).
 */
bool attribute_without_effect(const char *ns, size_t ns_length,
                              const char *name, size_t length)
{
    static const char *const standard[] = {"maybe_unused", "nodiscard",
                                           "deprecated", "likely", "unlikely"};
    /* availability: platform versions, for diagnostics only;
       trivial_abi: a class-head's is the class's
       (class_head_has_trivial_abi), elsewhere clang ignores it */
    /* [impl.clang] nomerge: "calls ... are never merged", so that each
       keeps its own source location; what the program does is the same,
       and vcc has no way to ask code generation for it */
    static const char *const clang[] = {
        "preferred_name", "no_specializations", "lifetimebound", "availability",
        "trivial_abi", "nomerge", "not_tail_called",
        /* -Wunsafe-buffer-usage */
        "unsafe_buffer_usage"};
    if (!ns) {
        for (const char *s : standard)
            if (name_is(name, length, s))
                return true;
    } else if (name_is(ns, ns_length, "gnu")) {
        for (const char *s : gnu_without_effect)
            if (name_is(name, length, s))
                return true;
    } else if (name_is(ns, ns_length, "clang") ||
               name_is(ns, ns_length, "_Clang")) {
        for (const char *s : clang)
            if (name_is(name, length, s))
                return true;
        if (one_of(name, length, thread_safety))
            return true;
    }
    return false;
}

} // namespace

VPRIV bool gnu_attribute_without_effect(const char *name)
{
    for (const char *s : gnu_without_effect)
        if (!strcmp(name, s))
            return true;
    return false;
}

/*
 * The attribute-tokens with rules for a statement, by their identifier
 * (with or without the reserved __ around it, attribute_name):
 * [dcl.attr.likelihood] likely and unlikely, [dcl.attr.fallthrough]
 * fallthrough (also GNU's and clang's), clang's code_align and C++23's
 * assume (not in n4861).
 */
statement_attribute
semantic_analysis::statement_attribute_at(token_index t) const
{
    struct row {
        const char *name;
        statement_attribute attribute;
    };
    static constexpr row rows[] = {
        {"likely", statement_attribute::likely},
        {"unlikely", statement_attribute::unlikely},
        {"fallthrough", statement_attribute::fallthrough},
        {"code_align", statement_attribute::code_align},
        {"assume", statement_attribute::assume},
        {"musttail", statement_attribute::musttail},
        {"always_inline", statement_attribute::inlining},
        {"noinline", statement_attribute::inlining},
    };
    owned_buffer spelling;
    tokens.spelling(t, spelling.get());
    const char *name;
    size_t length;
    attribute_name(spelling, &name, &length);
    for (const row &r : rows)
        if (name_is(name, length, r.name))
            return r.attribute;
    return statement_attribute::other;
}

/* [ext:gnu_attributes] clang::preserve_most and clang::preserve_all, the
   gnu-attribute's flag; none for another attribute */
static GnuFlags preserve_flag(const char *ns, size_t ns_length,
                              const char *name, size_t length)
{
    if (!name_is(ns, ns_length, "clang") && !name_is(ns, ns_length, "_Clang"))
        return {};
    if (name_is(name, length, "preserve_most"))
        return GnuFlag::preserve_most;
    if (name_is(name, length, "preserve_all"))
        return GnuFlag::preserve_all;
    return {};
}

/*
 * [dcl.attr.grammar]/4: "Each attribute-specifier-seq is said to appertain
 * to some entity or statement, identified by the syntactic context where
 * it appears."  Whether every attribute of the attribute-specifier (or
 * -seq, or the list) at n is one that changes nothing vcc generates
 * (attribute_without_effect): only then may a declaration that has no rules
 * for attributes leave them out.
 */
bool semantic_analysis::attributes_without_effect(SyntaxElement n) const
{
    GnuFlags flags;
    return attributes_as_gnu(n, flags) && !flags;
}

/* The same, also accepting [dcl.attr.noreturn] noreturn (and
   gnu::noreturn), whose GCC flag goes into flags: GCC's noreturn says
   the same */
bool semantic_analysis::attributes_as_gnu(SyntaxElement n,
                                          GnuFlags &flags) const
{
    /* [dcl.attr.grammar]/6: "For an attribute-token (including an
       attribute-scoped-token) not specified in this document, the behavior is
       implementation-defined"; clang ignores one it does not know (a
       warning), whose __has_cpp_attribute is 0 */
    bool is_attribute_syntax =
        !n.is_token() &&
        n.is(syntax_kind::attribute_specifier_seq,
             syntax_kind::attribute_specifier, syntax_kind::attribute_list,
             syntax_kind::attribute);
    auto ignorable = [&](const char *ns, size_t ns_length, const char *name,
                         size_t length) {
        /* clang::reinitializes: for use-after-move checkers only */
        bool reinitializes = in_member_declaration && ns &&
                             name_is(ns, ns_length, "clang") &&
                             name_is(name, length, "reinitializes");
        /* [impl.clang] clang::musttail (and gnu::) promises a tail call, which
           code generation does not give everywhere: never ignored, though
           __has_cpp_attribute may answer 0 for it */
        if (ns &&
            (name_is(ns, ns_length, "clang") ||
             name_is(ns, ns_length, "_Clang") ||
             name_is(ns, ns_length, "gnu")) &&
            name_is(name, length, "musttail"))
            return false;
        return reinitializes ||
               attribute_without_effect(ns, ns_length, name, length) ||
               (is_attribute_syntax &&
                cpp_attribute_value(tokens.files.behavior, ns, ns_length, name,
                                    length) == 0);
    };
    owned_array<SyntaxElement> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxElement c = work.back();
        work.resize(work.size() - 1);
        if (c.is_token()) {
            token_kind k = tokens[c.token()].kind;
            if (k == token_kind::operator_or_punctuator)
                continue; /* [ [ , ] ] */
            owned_buffer spelling;
            tokens.spelling(c.token(), spelling.get());
            const char *name;
            size_t length;
            attribute_name(spelling, &name, &length);
            if (name_is(name, length, "noreturn")) {
                flags |= GnuFlag::noreturn;
                continue;
            }
            if (name_is(name, length, "no_unique_address")) {
                flags |= GnuFlag::no_unique_address;
                continue;
            }
            if (!ignorable(nullptr, 0, name, length))
                return false;
            continue;
        }
        if (c.is(syntax_kind::attribute_specifier) && c.size() > 2 &&
            c[2].is(syntax_kind::attribute_using_prefix)) {
            /* [dcl.attr.grammar]/3: "If an attribute-specifier contains an
               attribute-using-prefix, ... each attribute-token in that
               attribute-list is treated as if its identifier were prefixed
               with N::" */
            auto prefix = c[2];
            if (c[2].size() != 3 || !prefix[1].is_token())
                return false;
            owned_buffer ns_spelling;
            tokens.spelling(prefix[1].token(), ns_spelling.get());
            const char *ns;
            size_t ns_length;
            attribute_name(ns_spelling, &ns, &ns_length);
            owned_array<SyntaxElement> names;
            for (auto child : c.elements(3))
                names.append(child);
            while (!names.empty()) {
                SyntaxElement a = names.back();
                names.resize(names.size() - 1);
                if (!a.is_token()) {
                    auto an = a;
                    if (an.is(syntax_kind::attribute_list)) {
                        for (uint32_t i = 0; i < an.size(); i++)
                            names.append(a[i]);
                        continue;
                    }
                    /* an attribute: its token and an argument clause,
                       which none of these takes for anything vcc
                       generates */
                    if (!an.is(syntax_kind::attribute) || !an.size() ||
                        !a[0].is_token())
                        return false;
                    a = a[0];
                }
                if (tokens[a.token()].kind ==
                    token_kind::operator_or_punctuator)
                    continue; /* , ] ] */
                owned_buffer spelling;
                tokens.spelling(a.token(), spelling.get());
                const char *name;
                size_t length;
                attribute_name(spelling, &name, &length);
                GnuFlags kept = preserve_flag(ns, ns_length, name, length);
                if (name_is(ns, ns_length, "gnu") &&
                    name_is(name, length, "noreturn"))
                    flags |= GnuFlag::noreturn;
                else if (kept)
                    flags |= kept;
                else if (!ignorable(ns, ns_length, name, length))
                    return false;
            }
            continue;
        }
        if (c.is(syntax_kind::attribute_specifier_seq,
                 syntax_kind::attribute_specifier,
                 syntax_kind::attribute_list)) {
            for (auto child : c.elements())
                work.append(child);
            continue;
        }
        if (c.is(syntax_kind::attribute)) {
            /* the token and an attribute-argument-clause, which none of
               these takes for anything vcc generates */
            if (!c.size() || c[0].is(syntax_kind::attribute))
                return false;
            work.append(c[0]);
            continue;
        }
        if (!c.is(syntax_kind::attribute_scoped_token) || c.size() != 3 ||
            !c[0].is_token() || !c[2].is_token())
            /* an attribute-using-prefix, an alignment-specifier */
            return false;
        owned_buffer ns_spelling, spelling;
        tokens.spelling(c[0].token(), ns_spelling.get());
        tokens.spelling(c[2].token(), spelling.get());
        const char *ns, *name;
        size_t ns_length, length;
        attribute_name(ns_spelling, &ns, &ns_length);
        attribute_name(spelling, &name, &length);
        if (name_is(ns, ns_length, "gnu") &&
            name_is(name, length, "noreturn")) {
            flags |= GnuFlag::noreturn;
            continue;
        }
        if (GnuFlags kept = preserve_flag(ns, ns_length, name, length)) {
            flags |= kept;
            continue;
        }
        if (!ignorable(ns, ns_length, name, length))
            return false;
    }
    return true;
}

/* [ext:gnu_attributes] the same for a gnu-attribute-specifier (or its
   list): each attribute's name one of attribute_without_effect's gnu
   names, its arguments ignored */
bool semantic_analysis::gnu_attributes_without_effect(SyntaxElement n) const
{
    owned_array<SyntaxElement> work;
    work.append(n);
    bool any = false;
    while (!work.empty()) {
        SyntaxElement c = work.back();
        work.resize(work.size() - 1);
        SyntaxElement name_token = c;
        if (!c.is_token()) {
            if (c.is(syntax_kind::gnu_attribute_specifier,
                     syntax_kind::gnu_attribute_list,
                     syntax_kind::attribute_specifier_seq)) {
                for (auto child : c.elements())
                    work.append(child);
                continue;
            }
            if (c.is(syntax_kind::attribute_using_prefix))
                continue;
            /* an attribute with arguments: its name first */
            if (!c.is(syntax_kind::gnu_attribute) || !c.size() ||
                !c[0].is_token())
                return false;
            name_token = c[0];
            /* visibility("default") (libc++'s _LIBCPP_EXPORTED_FROM_ABI):
               the visibility every symbol vcc emits has already
               (gnu_attribute_specifier's rule) */
            owned_buffer spelling, value;
            tokens.spelling(name_token.token(), spelling.get());
            const char *name;
            size_t length;
            attribute_name(spelling, &name, &length);
            if (name_is(name, length, "visibility")) {
                if (c.size() != 4 || !c[2].is_token())
                    return false;
                tokens.spelling(c[2].token(), value.get());
                if (value.size() != 9 || memcmp(value.data(), "\"default\"", 9))
                    return false;
                any = true;
                continue;
            }
        }
        /* __attribute__ ( ( , ) ): not names; nor an attribute-namespace */
        if (tokens[name_token.token()].kind != token_kind::identifier ||
            is_operator(tokens[name_token.token() + 1],
                        preprocessing_op_or_punc::COLON_COLON))
            continue;
        owned_buffer spelling;
        tokens.spelling(name_token.token(), spelling.get());
        const char *name;
        size_t length;
        attribute_name(spelling, &name, &length);
        /* clang's attributes have a GNU spelling too */
        if (!attribute_without_effect("gnu", 3, name, length) &&
            !attribute_without_effect("clang", 5, name, length))
            return false;
        any = true;
    }
    return any;
}

/* whether every token of every attribute-argument-clause at c is a string
   literal, a parenthesis or a comma: a message ([dcl.attr.deprecated]/1,
   [dcl.attr.nodiscard]/1, [ext:gnu_attributes] no_specializations), which
   names nothing analysis would have to check */
bool semantic_analysis::attribute_arguments_are_messages(SyntaxElement c) const
{
    if (c.is_token())
        return true;
    if (!c.is(syntax_kind::attribute_argument_clause)) {
        for (auto child : c.elements())
            if (!attribute_arguments_are_messages(child))
                return false;
        return true;
    }
    for (token_index t = c.first_token(); t < c.end_token(); t++) {
        const token &x = tokens[t];
        if (x.kind == token_kind::literal &&
            x.literal == literal_kind::string_literal)
            continue;
        if (x.kind != token_kind::operator_or_punctuator)
            return false;
        preprocessing_op_or_punc op =
            preprocessing_op_or_punc_primary(x.op_or_punc);
        if (op != preprocessing_op_or_punc::LEFT_PARENTHESIS &&
            op != preprocessing_op_or_punc::RIGHT_PARENTHESIS &&
            op != preprocessing_op_or_punc::COMMA)
            return false;
    }
    return true;
}

/* a class-head's attribute-specifier-seq, attribute-specifier or
   gnu-attribute-specifier at c of attributes without effect only */
bool semantic_analysis::has_visibility_attribute(SyntaxElement c) const
{
    if (c.is_token())
        return false;
    /* (by identifier number: visibility or __visibility__, attribute_name's
       two spellings of it) */
    uint32_t plain = tokens.pp.identifier("visibility", 10) + 1;
    uint32_t reserved = tokens.pp.identifier("__visibility__", 14) + 1;
    for (token_index t = c.first_token(); t < c.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        if (id == plain || id == reserved)
            return true;
    }
    return false;
}

namespace
{

/* the diagnostic of an attribute that cannot appertain to subject */
const char *does_not_apply(AttributeSubject subject)
{
    switch (subject) {
    case AttributeSubject::variable:
        return "this attribute does not apply to a variable";
    case AttributeSubject::function:
        return "this attribute does not apply to a function";
    case AttributeSubject::class_:
        return "this attribute does not apply to a class";
    case AttributeSubject::enumeration:
        return "this attribute does not apply to an enumeration";
    case AttributeSubject::data_member:
        return "this attribute does not apply to a data member";
    case AttributeSubject::statement:
        return "this attribute does not apply to a statement";
    case AttributeSubject::other:
        break;
    }
    return "this attribute does not apply here";
}

} // namespace

void semantic_analysis::attribute_uses(SyntaxElement c,
                                       owned_array<AttributeUse> &out) const
{
    /* each element, and whether it is within GCC's syntax (__attribute__,
       [[gnu::...]] lists), where a name without a namespace is GCC's */
    struct Pending {
        SyntaxElement e;
        bool gnu;
    };
    owned_array<Pending> work;
    work.append({c, c.is(syntax_kind::gnu_attribute_specifier)});
    while (!work.empty()) {
        Pending p = work.back();
        work.resize(work.size() - 1);
        SyntaxElement e = p.e;
        AttributeUse use;
        use.at = e.index();
        /* [dcl.align]/1: "An alignment-specifier may be applied to a
           variable or to a class data member" (and to a class, [dcl.align]/1
           of C++23 by CWG2354; not to an enumeration) */
        if (e.is(syntax_kind::alignment_specifier)) {
            use.rule.known = true;
            use.rule.subclause = "dcl.align";
            use.rule.subjects = AttributeSubject::variable |
                                AttributeSubject::data_member |
                                AttributeSubject::class_;
            use.rule.flag = GnuFlag::aligned;
            out.append(use);
            continue;
        }
        if (e.is_node() &&
            !e.is(syntax_kind::attribute, syntax_kind::gnu_attribute)) {
            bool gnu = p.gnu || e.is(syntax_kind::gnu_attribute_specifier);
            if (!e.is(syntax_kind::attribute_using_prefix))
                for (auto child : e.elements())
                    work.append({child, gnu});
            continue;
        }
        /* an attribute: its attribute-token, attribute-namespace :: name
           or name */
        SyntaxElement name_token = e;
        token_index ns;
        if (e.is_node()) {
            name_token = e[0];
            if (name_token.is(syntax_kind::attribute_scoped_token) &&
                name_token.size() == 3) {
                ns = name_token[0].token();
                name_token = name_token[2];
            }
            if (!name_token.is_token()) {
                out.append(use);
                continue;
            }
        } else if (tokens[e.token()].kind != token_kind::identifier ||
                   is_operator(tokens[e.token() + 1],
                               preprocessing_op_or_punc::COLON_COLON)) {
            /* punctuation, __attribute__, an attribute-namespace */
            continue;
        }
        owned_buffer spelling;
        tokens.spelling(name_token.token(), spelling.get());
        const char *name;
        size_t length;
        attribute_name(spelling, &name, &length);
        /* GCC's __attribute__ and [[gnu::NAME]], clang's [[clang::NAME]] */
        bool standard_syntax = !p.gnu && !e.is(syntax_kind::gnu_attribute);
        owned_buffer ns_spelling;
        if (ns)
            tokens.spelling(ns, ns_spelling.get());
        if (standard_syntax && !ns) {
            if (const standard_attribute *a =
                    find_standard_attribute(name, length)) {
                use.rule.known = true;
                use.rule.subclause = a->subclause;
                use.rule.subjects = a->subjects;
            }
        } else if (!ns ||
                   name_is(ns_spelling.data(), ns_spelling.size(), "gnu") ||
                   name_is(ns_spelling.data(), ns_spelling.size(), "clang")) {
            use.rule = gnu_attribute_rule_named(name, length);
            if (!use.rule.known &&
                (attribute_without_effect("gnu", 3, name, length) ||
                 attribute_without_effect("clang", 5, name, length))) {
                use.rule.known = true;
                use.rule.subjects = AttributeSubjects::any();
            }
        }
        out.append(use);
    }
}

analysis_result semantic_analysis::attributes_appertain(
    SyntaxElement c, AttributeSubject subject, GnuFlags &flags)
{
    owned_array<AttributeUse> uses;
    attribute_uses(c, uses);
    for (const AttributeUse &use : uses) {
        if (!use.rule.known)
            return not_supported_because(use.at, "dcl.attr.grammar",
                                         "an attribute analysis has no rule "
                                         "for here");
        if (!use.rule.subjects.has(subject))
            return ill_formed(use.at, does_not_apply(subject),
                              use.rule.subclause);
        flags |= use.rule.flag;
    }
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::enum_head_attributes(SyntaxElement c)
{
    GnuFlags flags;
    VTRY(r, attributes_appertain(c, AttributeSubject::enumeration, flags));
    /* packed, aligned, visibility: the enumeration's layout or symbols */
    if (flags)
        return not_supported_because(
            c.index(), "dcl.enum",
            "a layout or symbol attribute of an enumeration");
    return analysis_result::well_formed;
}

bool semantic_analysis::class_head_attributes_without_effect(
    SyntaxElement c) const
{
    if (c.is_token() || has_visibility_attribute(c))
        return false;
    if (c.is(syntax_kind::gnu_attribute_specifier))
        return gnu_attributes_without_effect(c);
    if (c.is(syntax_kind::attribute_specifier))
        return attributes_without_effect(c);
    if (!c.is(syntax_kind::attribute_specifier_seq))
        return false;
    for (auto child : c.elements())
        if (!class_head_attributes_without_effect(child))
            return false;
    return true;
}

/* [dcl.align]/1: whether c is an attribute-specifier-seq of
   alignment-specifiers and attributes without effect only
   ([[nodiscard]] alignas(16), llvm's Repeated) */
bool semantic_analysis::alignment_attribute_seq(SyntaxElement c) const
{
    if (!c.is(syntax_kind::attribute_specifier_seq))
        return false;
    for (auto k : c.elements())
        if (!k.is(syntax_kind::alignment_specifier) &&
            !class_head_attributes_without_effect(k))
            return false;
    return true;
}

} // namespace cplusplus
