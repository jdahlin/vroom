/*
 * template-id.cpp: [temp.names] Names of template specializations.
 *
 *     simple-template-id:
 *         template-name < template-argument-list_opt >
 *
 *     template-id:
 *         simple-template-id
 *         operator-function-id < template-argument-list_opt >
 *         literal-operator-id < template-argument-list_opt >
 *
 *     template-name:
 *         identifier
 *
 *     template-argument-list:
 *         template-argument ..._opt
 *         template-argument-list , template-argument ..._opt
 *
 *     template-argument:
 *         constant-expression
 *         type-id
 *         id-expression
 *
 * Where a name followed by < is a template-id is decided where the name is
 * (decl-specifier.cpp, id-expression.cpp, declarator.cpp, base-clause.cpp,
 * ...), by [temp.names]/2 and /4 through names_template(); this file is the
 * argument list and its end.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [temp.names]/2: "A name is considered to refer to a template if name
 * lookup finds a template-name or an overload set that contains a function
 * template. A name is also considered to refer to a template if it is an
 * unqualified-id followed by a < and name lookup either finds one or more
 * functions or finds nothing." (the second sentence is P0846R0, C++20).
 * /4: after the keyword template, "a < token is always assumed to introduce
 * a template-argument-list".
 */
bool Parser::names_template(NameKind kind, bool qualified,
                            bool template_keyword)
{
    if (template_keyword || is_template_kind(kind))
        return true;
    return !qualified &&
           (kind == NameKind::Function || kind == NameKind::NotDeclared) &&
           tokens.files.behavior.has(LanguageFeature::FunctionNamesBeforeLess);
}

NameKind Parser::lookup_qualified_or_specialization(
    ScopeIndex scope, uint32_t name, Optional<ScopeIndex &> found,
    Optional<bool &> dependent, bool nested) const
{
    const bool qualifier_depends = dependent && dependent.value();
    auto lookup = [&](ScopeIndex in) {
        if (dependent)
            dependent.value() = qualifier_depends;
        if (nested)
            return names.lookup_qualified_nested(in, name, found, dependent);
        return names.lookup_qualified(in, name, found, dependent);
    };
    NameKind kind = lookup(scope);
    if (kind != NameKind::NotDeclared)
        return kind;
    for (size_t s = specialization_regions.size(); s-- > 0;) {
        const auto &r = specialization_regions[s];
        if (r.primary != scope)
            continue;
        kind = lookup(r.region);
        if (kind != NameKind::NotDeclared)
            return kind;
    }
    /* [class.pre]/2: before a ::, the injected-class-name of a base class the
       parser does not know, an argument of the specialization (Helper<Base>
       and an alias of it, Helper deriving from its parameter):
       Alias::Base::member() */
    if (nested && names.kind_of(scope) == ScopeKind::Class &&
        names.has_unresolved_base(scope) && !names.within_template()) {
        ScopeIndex region = 0;
        kind = names.lookup_unqualified_nested(name, region);
        if (kind == NameKind::TypeName && region &&
            names.kind_of(region) == ScopeKind::Class) {
            if (found)
                found.value() = region;
            return kind;
        }
    }
    return NameKind::NotDeclared;
}

NameKind Parser::declared_kind(NameKind plain)
{
    if (template_scope != names.declaring_scope())
        return plain;
    /* [temp.pre]/1: "A template-declaration can appear only as a namespace
       scope or class scope declaration. Its declaration shall not be an
       export-declaration. In a function template declaration, the last
       component of the declarator-id shall not be a template-id." */
    switch (plain) {
    case NameKind::TypeName:
        return NameKind::TemplateName;
    case NameKind::Function:
        return NameKind::FunctionTemplate;
    case NameKind::Other:
        return NameKind::VariableTemplate;
    default:
        return plain;
    }
}

/*
 * [temp.names]/3: whether `member`, named after the '>' at lookahead `close`
 * and a ::, is a template's name: rank<T>::value.  Of a class template that the
 * parser finds, its member says so where the arguments depend on no template
 * parameter, and inside the template, where rank<T> is the current instantiation
 * ([temp.dep.type]/1).  A member of an unknown specialization is one only after
 * the keyword template.  Nothing where the parser does not know.
 */
Optional<bool> Parser::specialization_member_is_template(unsigned close,
                                                         uint32_t member)
{
    unsigned depth = 0;
    unsigned open = close;
    bool dependent = false;
    /* (a bracketed argument's own < and > are not told apart here) */
    bool brackets = false;
    for (;; open--) {
        const Token &t = peek(open);
        if (is_operator(t, PreprocessingOpOrPunc::Greater))
            depth++;
        else if (is_operator(t, PreprocessingOpOrPunc::GreaterGreater))
            depth += 2;
        else if (is_operator(t, PreprocessingOpOrPunc::Less) && !--depth)
            break;
        if (!open)
            return {};
        brackets = brackets || is_closing_bracket(t);
        if (!at_identifier(open) ||
            is_operator(peek(open - 1), PreprocessingOpOrPunc::ColonColon))
            continue;
        ScopeIndex region = 0;
        bool depends = false;
        names.lookup_unqualified(tokens.identifier(position + open), region,
                                 depends);
        dependent = dependent || depends;
    }
    Optional<bool> unknown;
    if (dependent)
        unknown = false;
    if (brackets || !open || !at_identifier(open - 1) ||
        (open >= 2 &&
         is_operator(peek(open - 2), PreprocessingOpOrPunc::ColonColon)))
        return unknown;
    ScopeIndex region = 0;
    bool depends = false;
    if (names.lookup_unqualified(tokens.identifier(position + open - 1), region,
                                 depends) != NameKind::TemplateName ||
        !region || (dependent && !names.encloses_current(region)))
        return unknown;
    /* [temp.expl.spec]/7: an explicit specialization has its own members */
    const TokenIndex id_first = position + open - 1;
    const TokenIndex end = position + close + 1;
    const ScopeIndex named = specialization_region(region, id_first, end);
    NameKind kind = names.lookup_qualified(named, member);
    if (kind == NameKind::NotDeclared)
        return unknown;
    return is_template_kind(kind);
}

/*
 * [temp.names]/3: whether the < at lookahead i is the operator, as the token
 * before it names no template: after a literal, as in
 * R<0 < N<T>::value, T>; after a ')' that is not operator()'s, as in
 * C<sizeof(T) < 4>; after an unqualified name declared as a variable or
 * enumerator, as in C<x < 4>; after a template-id, as in C<V<T> < 64>; after a
 * specialization's member that is no template, as in C<N<T>::value < 4>.
 */
bool Parser::less_than_operator(unsigned i)
{
    const Token &before = peek(i - 1);
    if (before.kind == TokenKind::Literal)
        return true;
    /* (after a template-id, V<T> < 64: nothing with arguments takes more) */
    if (is_operator(before, PreprocessingOpOrPunc::Greater))
        return true;
    if (is_operator(before, PreprocessingOpOrPunc::RightParenthesis))
        return !(
            i >= 3 &&
            is_operator(peek(i - 2), PreprocessingOpOrPunc::LeftParenthesis) &&
            at(StandardKeyword::Operator, i - 3));
    if (!at_identifier(i - 1))
        return false;
    /* (a member of a specialization, N<T>::value < 4: what no class declares
       as a member template is none) */
    if (i >= 3 && is_operator(peek(i - 2), PreprocessingOpOrPunc::ColonColon) &&
        is_operator(peek(i - 3), PreprocessingOpOrPunc::Greater)) {
        uint32_t member = tokens.identifier(position + i - 1);
        if (auto known = specialization_member_is_template(i - 3, member))
            return !*known;
        return !names.declared_as_member_template(member) &&
               !names.declared_as_member_variable_template(member);
    }
    if (i >= 2 &&
        (is_operator(peek(i - 2), PreprocessingOpOrPunc::ColonColon) ||
         is_operator(peek(i - 2), PreprocessingOpOrPunc::Dot) ||
         is_operator(peek(i - 2), PreprocessingOpOrPunc::Arrow) ||
         at(StandardKeyword::Template, i - 2)))
        return false;
    uint32_t name = tokens.identifier(position + i - 1);
    return names.lookup_unqualified(name) == NameKind::Other &&
           !names.declared_as_member_template(name) &&
           !names.declared_as_member_variable_template(name);
}

/*
 * The lookahead after a template-argument-list's '>', without parsing it:
 * its '<' and '>' counted outside the brackets nested in it, a '>>' as two
 * '>' ([temp.names]/3) from C++11 on.  This is how far a name that is a
 * template-name reaches, for the decisions taken before the parse (what a
 * decl-specifier-seq or a statement starts with); the parse itself is
 * template_argument_list's.  A '>>' (or '>>=') whose first '>' ends
 * the group leaves its rest as the next token: the end is that token's
 * index, so that what follows the group is never taken for '::' or '<'.
 * A < right after a literal is the operator, not a group's opening.
 * A '>=' is the operator, as after an expression in the parse
 * (binary_expression); it is split only after a type-id.
 */
unsigned Parser::angle_group_end(unsigned ahead)
{
    if (tokens.files.behavior.has(LanguageFeature::RightAngleBrackets))
        return angle_group_end(ahead, true);
    unsigned end = angle_group_end(ahead, false);
    /* (what only a >> read as two > ends: accept_closing_angle's error) */
    if (!end)
        end = angle_group_end(ahead, true);
    return end;
}

unsigned Parser::angle_group_end(unsigned ahead, bool right_angles)
{
    unsigned depth = 0;
    for (unsigned i = ahead;; i++) {
        if (tokens.at_end(position + i))
            return 0;
        const Token &t = peek(i);
        if (is_operator(t, PreprocessingOpOrPunc::Less)) {
            if (i == ahead || !less_than_operator(i))
                depth++;
        } else if (is_operator(t, PreprocessingOpOrPunc::Greater)) {
            if (!--depth)
                return i + 1;
        } else if (right_angles &&
                   is_operator(t, PreprocessingOpOrPunc::GreaterGreater)) {
            if (depth == 1)
                return i;
            if (depth == 2)
                return i + 1;
            depth -= 2;
        } else if (is_operator(t, PreprocessingOpOrPunc::LeftParenthesis) ||
                   is_operator(t, PreprocessingOpOrPunc::LeftBracket) ||
                   is_operator(t, PreprocessingOpOrPunc::LeftBrace)) {
            unsigned end = group_end(i);
            if (end <= i + 1)
                return 0;
            i = end - 1;
        } else if (is_operator(t, PreprocessingOpOrPunc::Semicolon) ||
                   is_operator(t, PreprocessingOpOrPunc::RightParenthesis) ||
                   is_operator(t, PreprocessingOpOrPunc::RightBracket) ||
                   is_operator(t, PreprocessingOpOrPunc::RightBrace)) {
            return 0;
        }
    }
}

/*
 * [temp.names]/3: "When parsing a template-argument-list, the first
 * non-nested > is taken as the ending delimiter rather than a greater-than
 * operator. Similarly, the first non-nested >> is treated as two
 * consecutive but distinct > tokens, the first of which is taken as the end
 * of the template-argument-list and completes the template-id."  A >= or >>=
 * is one token and ends no list (clang and gcc ask for a space there).
 * Before C++11 a >> is the shift operator ([diff.cpp03.temp]/1), and one that
 * is not after an expression is an error clang reads as two > too.
 */
bool Parser::at_closing_angle()
{
    return at(PreprocessingOpOrPunc::Greater) ||
           at(PreprocessingOpOrPunc::GreaterGreater);
}

/* ... after an expression, whose operator it could be */
bool Parser::at_greater_as_closing_angle()
{
    return at(PreprocessingOpOrPunc::Greater) ||
           (at(PreprocessingOpOrPunc::GreaterGreater) &&
            tokens.files.behavior.has(LanguageFeature::RightAngleBrackets));
}

/*
 * Whether the '<' at the current token has a matching '>' (angle_group_end)
 * that a '(' or a '::' follows: the only template-id a speculative parse
 * after a name of unknown kind keeps.
 */
bool Parser::angle_group_follows_call()
{
    unsigned end = angle_group_end(0);
    return end && (at(PreprocessingOpOrPunc::LeftParenthesis, end) ||
                   at(PreprocessingOpOrPunc::ColonColon, end));
}

/* ... and the call has an argument ([impl.clang] a call of an undeclared
   name that has none searches nothing) */
bool Parser::angle_group_follows_call_with_arguments()
{
    unsigned end = angle_group_end(0);
    return end && at(PreprocessingOpOrPunc::LeftParenthesis, end) &&
           !at(PreprocessingOpOrPunc::RightParenthesis, end + 1);
}

bool Parser::accept_closing_angle()
{
    if (at(PreprocessingOpOrPunc::Greater))
        return accept(PreprocessingOpOrPunc::Greater);
    if (!at_closing_angle())
        return false;
    if (!tokens.files.behavior.has(LanguageFeature::RightAngleBrackets))
        diagnostics.issue(DiagnosticId::ErrTwoRightAngleBrackets,
                          tokens.location(position));
    /* the first '>' of a '>>' ends the list; the second is the current
       token until it is consumed */
    Token rest = peek();
    rest.op_or_punc = PreprocessingOpOrPunc::Greater;
    pending.append(SyntaxChild::token(position));
    tree.split_tokens.append(position);
    split_active = true;
    split_rest = rest;
    return true;
}

/*
 * The name since mark (an identifier, an operator-function-id or a
 * literal-operator-id), then < template-argument-list_opt >.
 */
NodeIndex Parser::template_id_rest(size_t mark, TokenIndex first,
                                   SyntaxKind kind)
{
    NestingLevel level(*this);
    if (!nesting_within_limit("template-argument-lists nested no deeper "
                              "than this implementation's limit"))
        return 0;
    add_token(); /* < */
    {
        FlagSet greater(greater_is_operator, false);
        if (!at_closing_angle()) {
            template_argument_list();
            if (failed())
                return 0;
        }
    }
    if (!accept_closing_angle())
        return expected("'>' to end the template-argument-list", "temp.names");
    return finish_node(kind, mark, first);
}

/*
 * One template-argument passes through, as does a list of one without its
 * ellipsis.  [temp.variadic]/5: "A pack expansion consists of a pattern
 * and an ellipsis"; a template-argument followed by ... is one (C++11).
 */
NodeIndex Parser::template_argument_list()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    bool expansion = false;
    for (;;) {
        template_argument();
        if (failed())
            return 0;
        count++;
        if (at(PreprocessingOpOrPunc::Ellipsis)) {
            add_token();
            expansion = true;
        }
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
    }
    if (count == 1 && !expansion)
        return 0;
    return finish_node(SyntaxKind::TemplateArgumentList, mark, first);
}

/*
 * [temp.arg]/2: "In a template-argument, an ambiguity between a type-id
 * and an expression is resolved to a type-id, regardless of the form of
 * the corresponding template-parameter."  So a type-id that ends where the
 * template-argument can end is the argument; else it is an expression.
 * The third alternative, id-expression (a template template argument,
 * [temp.arg.template]/1), is an expression's id-expression to the parser.
 */
/* whether an unqualified name of the tokens from lookahead `first` to `end`
   depends on a template parameter */
bool Parser::names_dependent(unsigned first, unsigned end)
{
    for (unsigned i = first; i < end; i++) {
        const Token &before = peek(i - 1);
        if (!at_identifier(i) ||
            is_operator(before, PreprocessingOpOrPunc::ColonColon) ||
            is_operator(before, PreprocessingOpOrPunc::Dot) ||
            is_operator(before, PreprocessingOpOrPunc::Arrow))
            continue;
        ScopeIndex region = 0;
        bool dependent = false;
        names.lookup_unqualified(tokens.identifier(position + i), region,
                                 dependent);
        if (dependent)
            return true;
    }
    return false;
}

NodeIndex Parser::template_argument()
{
    /* [ext:clang_later_edition_features] template-argument:
       braced-init-list (CWG2450) */
    if (at(PreprocessingOpOrPunc::LeftBrace))
        return braced_init_list();
    /* a namespace's or a type's name and then ':' is neither a type-id
       nor an expression whatever the names are ([impl.clang] "unexpected
       ':' in nested name specifier; did you mean '::'?") */
    if (at_identifier() && at(PreprocessingOpOrPunc::Colon, 1)) {
        ScopeIndex region{};
        bool dependent = false;
        NameKind kind = names.lookup_unqualified(tokens.identifier(position),
                                                 region, dependent);
        bool region_named =
            kind == NameKind::NamespaceName || kind == NameKind::TypeName;
        /* [impl.clang] the argument is read with the :: meant */
        if (region_named && at_identifier(2) &&
            tokens.read_as_scope(position + 1)) {
            violation("'::' after a namespace-name in a nested-name-specifier, "
                      "not ':'",
                      "expr.prim.id.qual", position + 1);
        } else if (region_named)
            return violates_whatever_the_names(
                "'::' after a namespace-name in a nested-name-specifier, "
                "not ':'",
                "expr.prim.id.qual", position + 1);
    }
    const auto at_end = [this] {
        return at(PreprocessingOpOrPunc::Comma) ||
               at(PreprocessingOpOrPunc::Ellipsis) || at_closing_angle();
    };
    /* decltype(e)::T::x, a value or a type by what e is: an id-expression,
       which analysis takes for the type it names (member_type_named), and so
       decltype(e)::x(), a call or a function type (decltype(e)::x() const is
       only a type) */
    if (at(StandardKeyword::Decltype) &&
        at(PreprocessingOpOrPunc::ColonColon, group_end(1))) {
        TentativeParse attempt(*this);
        /* [temp.res]/4: what a dependent one qualifies is no type without
           typename: C<decltype(f<T>())::size()> is given a value */
        const bool dependent = names_dependent(2, group_end(1));
        NodeIndex n = constant_expression();
        bool either = false;
        if (!failed() && n && tree[n].kind == SyntaxKind::QualifiedId) {
            either = tokens[position - 1].kind == TokenKind::Identifier;
        } else if (!failed() && n &&
                   tree[n].kind == SyntaxKind::PostfixExpression &&
                   tree[n].child_count == 3) {
            const SyntaxChild called = tree.children(n)[0];
            either = !called.is_token() &&
                     tree[called.node()].kind == SyntaxKind::QualifiedId &&
                     is_operator(tokens[position - 2],
                                 PreprocessingOpOrPunc::LeftParenthesis);
        }
        if (!failed() && n && (dependent || either) && at_end()) {
            attempt.commit();
            return n;
        }
    }
    FailureState as_type;
    {
        TentativeParse attempt(*this);
        NodeIndex n = type_id();
        if (!failed() && at_end()) {
            attempt.commit();
            return n;
        }
        if (!failed())
            expected("',' or '>' after the template-argument", "temp.names");
        as_type = failure;
    }
    FailureState as_expression;
    {
        TentativeParse attempt(*this);
        NodeIndex n = constant_expression();
        if (!failed()) {
            attempt.commit();
            return n;
        }
        as_expression = failure;
    }
    if (as_type.beyond_step || as_expression.beyond_step)
        return beyond_this_step();
    if (as_type.at > as_expression.at)
        failure = as_type;
    else
        failure = as_expression;
    return 0;
}

} // namespace cplusplus

} // extern "C++"
