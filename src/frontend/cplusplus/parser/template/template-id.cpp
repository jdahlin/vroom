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
#include "../../cplusplus-internal.h"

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
    auto lookup = [&](ScopeIndex in) {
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
 * [temp.names]/3: whether the < at lookahead i is the operator, as the token
 * before it names no template: after a literal, as in
 * R<0 < N<T>::value, T>; after a ')' that is not operator()'s, as in
 * C<sizeof(T) < 4>; after an unqualified name declared as a variable or
 * enumerator, as in C<x < 4>.
 */
bool Parser::less_than_operator(unsigned i)
{
    const Token &before = peek(i - 1);
    if (before.kind == TokenKind::Literal)
        return true;
    if (is_operator(before, PreprocessingOpOrPunc::RightParenthesis))
        return !(
            i >= 3 &&
            is_operator(peek(i - 2), PreprocessingOpOrPunc::LeftParenthesis) &&
            at(StandardKeyword::Operator, i - 3));
    if (!at_identifier(i - 1))
        return false;
    /* a name after ::, with no template before it, is a template's only
       when lookup in its qualifier finds one: a variable's (S::value < 3,
       R::value < N) and, after a template-id (a dependent qualifier, whose
       member is no template without the keyword), a member no class
       declares as a template are operands */
    if (i >= 3 && is_operator(peek(i - 2), PreprocessingOpOrPunc::ColonColon) &&
        !at(StandardKeyword::Template, i - 3)) {
        uint32_t member = tokens.identifier(position + i - 1);
        if (is_operator(peek(i - 3), PreprocessingOpOrPunc::Greater)) {
            /* the template-id's arguments name a template parameter: the
               qualifier is dependent, whatever it declares */
            unsigned depth = 0;
            for (unsigned k = i - 3;; k--) {
                const Token &q = peek(k);
                if (is_operator(q, PreprocessingOpOrPunc::Greater))
                    depth++;
                else if (is_operator(q, PreprocessingOpOrPunc::Less) &&
                         !--depth)
                    break;
                else if (q.kind == TokenKind::Identifier &&
                         names.finds_template_parameter(
                             tokens.identifier(position + k)))
                    return true;
                if (k == 0)
                    break;
            }
            return !names.declared_as_member_template(member) &&
                   !names.declared_as_member_variable_template(member);
        }
        if (at_identifier(i - 3) &&
            (i < 4 ||
             !is_operator(peek(i - 4), PreprocessingOpOrPunc::ColonColon))) {
            ScopeIndex scope{};
            NameKind outer = names.lookup_unqualified_nested(
                tokens.identifier(position + i - 3), scope);
            if (outer == NameKind::TypeName || outer == NameKind::NamespaceName)
                return names.lookup_qualified(scope, member) == NameKind::Other;
        }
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
    bool right_angles =
        tokens.files.behavior.has(LanguageFeature::RightAngleBrackets);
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
                   (is_operator(t, PreprocessingOpOrPunc::GreaterGreater) ||
                    is_operator(t,
                                PreprocessingOpOrPunc::GreaterGreaterEqual))) {
            if (depth == 1)
                return i;
            if (depth == 2) {
                if (is_operator(t, PreprocessingOpOrPunc::GreaterGreater))
                    return i + 1;
                return i;
            }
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
 * of the template-argument-list and completes the template-id."  The same
 * holds for the > that begins a >= or >>= (clang splits those as well).
 * Before C++11 a >> is the shift operator ([diff.cpp03.temp]/1).
 */
bool Parser::at_closing_angle()
{
    if (at(PreprocessingOpOrPunc::Greater) ||
        at(PreprocessingOpOrPunc::GreaterEqual))
        return true;
    if (!tokens.files.behavior.has(LanguageFeature::RightAngleBrackets))
        return false;
    return at(PreprocessingOpOrPunc::GreaterGreater) ||
           at(PreprocessingOpOrPunc::GreaterGreaterEqual);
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
    /* the first '>' of the token ends the list; the rest is the current
       token until it is consumed */
    Token rest = peek();
    switch (preprocessing_op_or_punc_primary(rest.op_or_punc)) {
    case PreprocessingOpOrPunc::GreaterGreater:
        rest.op_or_punc = PreprocessingOpOrPunc::Greater;
        break;
    case PreprocessingOpOrPunc::GreaterEqual:
        rest.op_or_punc = PreprocessingOpOrPunc::Equal;
        break;
    default:
        rest.op_or_punc = PreprocessingOpOrPunc::GreaterEqual;
        break;
    }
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
NodeIndex Parser::template_argument()
{
    /* template-argument: braced-init-list (CWG2450, a C++26
       production): a later edition's */
    if (at(PreprocessingOpOrPunc::LeftBrace))
        return beyond_this_step();
    /* a namespace's or a type's name and then ':' is neither a type-id
       nor an expression whatever the names are ([impl.clang] "unexpected
       ':' in nested name specifier; did you mean '::'?") */
    if (at_identifier() && at(PreprocessingOpOrPunc::Colon, 1)) {
        ScopeIndex region{};
        bool dependent = false;
        NameKind kind = names.lookup_unqualified(tokens.identifier(position),
                                                 region, dependent);
        if (kind == NameKind::NamespaceName || kind == NameKind::TypeName)
            return violates_whatever_the_names(
                "'::' after a namespace-name in a nested-name-specifier, "
                "not ':'",
                "expr.prim.id.qual", position + 1);
    }
    FailureState as_type;
    {
        TentativeParse attempt(*this);
        NodeIndex n = type_id();
        if (!failed() &&
            (at(PreprocessingOpOrPunc::Comma) ||
             at(PreprocessingOpOrPunc::Ellipsis) || at_closing_angle())) {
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
