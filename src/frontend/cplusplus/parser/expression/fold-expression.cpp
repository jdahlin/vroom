/*
 * fold-expression.cpp: [expr.prim.fold] Fold expressions, and
 * [expr.prim.req] Requires expressions with its subclauses.
 *
 *     fold-expression:
 *         ( cast-expression fold-operator ... )
 *         ( ... fold-operator cast-expression )
 *         ( cast-expression fold-operator ... fold-operator cast-expression )
 *
 *     fold-operator: one of
 *         +   -   *   /   %   ^   &   |   <<   >>
 *         +=  -=  *=  /=  %=  ^=  &=  |=  <<=  >>=  =
 *         ==  !=  <   >   <=  >=  &&  ||  ,    .*   ->*
 *
 * [expr.prim.fold]/3: "In a binary fold, op1 and op2 shall be the same
 * fold-operator, and either e1 shall contain an unexpanded pack or e2 shall
 * contain an unexpanded pack, but not both."  The first half is a rule on
 * the form, checked; the packs are semantic.  N4295 (C++17).
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

namespace
{

/* [expr.prim.fold]: fold-operator, the binary operators of [expr.mul] to
   [expr.comma] and every assignment-operator */
bool is_fold_operator(const Token &t)
{
    if (is_assignment_operator(t))
        return true;
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (t.op_or_punc) {
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Star:
    case PreprocessingOpOrPunc::Slash:
    case PreprocessingOpOrPunc::Percent:
    case PreprocessingOpOrPunc::Caret:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Bar:
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::AmpersandAmpersand:
    case PreprocessingOpOrPunc::BarBar:
    case PreprocessingOpOrPunc::Comma:
    case PreprocessingOpOrPunc::DotStar:
    case PreprocessingOpOrPunc::ArrowStar:
        return true;
    default:
        return false;
    }
}

} // namespace

/* at '(': whether a fold-operator followed by ... is in the parentheses
   outside the brackets nested in them, or ... begins them */
bool Parser::fold_expression_follows()
{
    if (at(PreprocessingOpOrPunc::Ellipsis, 1))
        return true;
    /* the template argument lists opened by 'name <' and not closed yet:
       the '>' closing one is no fold-operator, as in
       (_And<is_copy_assignable<const _Tp>...>::value) ([temp.names]/3) */
    constexpr OperatorSet sought =
        TokenStream::brackets |
        operator_set({PreprocessingOpOrPunc::Semicolon,
                      PreprocessingOpOrPunc::Less,
                      PreprocessingOpOrPunc::Greater,
                      PreprocessingOpOrPunc::GreaterGreater,
                      PreprocessingOpOrPunc::Ellipsis});
    unsigned angles = 0;
    unsigned angle = 0; /* the last that opened or closed a list */
    for (unsigned i = 1;; i++) {
        i = tokens.next_of(position + i, sought).index() - position.index();
        const Token &t = peek(i);
        if (t.kind == TokenKind::EndOfFile || is_closing_bracket(t) ||
            is_operator(t, PreprocessingOpOrPunc::Semicolon))
            return false;
        if (closing_bracket(t) != PreprocessingOpOrPunc::Count) {
            unsigned end = group_end(i);
            if (end <= i + 1)
                return false;
            i = end - 1;
        } else if (is_operator(t, PreprocessingOpOrPunc::Less)) {
            /* (t < ...) is a fold: no template argument list begins with
               ... */
            if (peek(i - 1).kind == TokenKind::Identifier &&
                !at(PreprocessingOpOrPunc::Ellipsis, i + 1)) {
                angles++;
                angle = i;
            }
        } else if (is_operator(t, PreprocessingOpOrPunc::Ellipsis)) {
            /* inside a template argument list, op ... is a pack expansion of
               a type or an expression (is_invocable_v<_Args &&...>,
               [temp.variadic]/5), not a fold */
            if (angles == 0 && i > 1 && angle != i - 1 &&
                is_fold_operator(peek(i - 1)))
                return true;
        } else if (angles > 0) {
            if (is_operator(t, PreprocessingOpOrPunc::GreaterGreater) &&
                angles > 1)
                angles--;
            angles--;
            angle = i;
        }
    }
}

/* clang's ext_fold_expression, at the fold's ... */
void Parser::fold_extension(TokenIndex ellipsis)
{
    if (later_edition_extension(LanguageFeature::FoldExpressions, ellipsis))
        diagnostics.issue(DiagnosticId::ExtFoldExpression,
                          tokens.location(ellipsis));
}

NodeIndex Parser::fold_expression()
{
    /* [expr.prim.fold]; before C++17 clang's extension, which libc++'s
       C++14 headers use ([ext:clang_later_edition_features]) */
    size_t mark = begin_node();
    TokenIndex first = position;
    FlagSet greater(greater_is_operator, true);
    add_token(); /* ( */
    if (at(PreprocessingOpOrPunc::Ellipsis)) {
        /* ( ... fold-operator cast-expression ) */
        fold_extension(position);
        add_token();
        if (!is_fold_operator(peek()))
            return expected("a fold-operator after '...'", "expr.prim.fold");
        add_token();
        cast_expression();
        if (failed())
            return 0;
    } else {
        cast_expression();
        if (failed())
            return 0;
        if (!is_fold_operator(peek()) ||
            !at(PreprocessingOpOrPunc::Ellipsis, 1))
            return expected("a fold-operator and '...' after the "
                            "cast-expression",
                            "expr.prim.fold");
        TokenIndex op1 = position;
        add_token();
        fold_extension(position);
        add_token(); /* ... */
        if (is_fold_operator(peek())) {
            /* [expr.prim.fold]/3: "op1 and op2 shall be the same
               fold-operator" */
            if (preprocessing_op_or_punc_primary(peek().op_or_punc) !=
                preprocessing_op_or_punc_primary(tokens[op1].op_or_punc))
                return violates("the same fold-operator on both sides",
                                "expr.prim.fold", position);
            add_token();
            cast_expression();
            if (failed())
                return 0;
        }
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the fold-expression", "expr.prim.fold");
    return finish_node(SyntaxKind::FoldExpression, mark, first);
}

/*
 * [expr.prim.req]:
 *
 *     requires-expression:
 *         requires requirement-parameter-list_opt requirement-body
 *
 *     requirement-parameter-list:
 *         ( parameter-declaration-clause_opt )
 *
 *     requirement-body:
 *         { requirement-seq }
 *
 *     requirement-seq:
 *         requirement
 *         requirement-seq requirement
 *
 * [expr.prim.req]/5: "The requirement-parameter-list ... introduces local
 * parameters" whose scope is the requirement-body ([basic.scope.param]);
 * /5 "A local parameter shall not have a default argument" is semantic.
 * P0734R0 (C++20).
 */
NodeIndex Parser::requires_expression()
{
    if (!tokens.files.behavior.has(LanguageFeature::Concepts))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    FlagSet greater(greater_is_operator, true);
    add_token(); /* requires */
    DeclarativeRegion parameters(names, ScopeKind::FunctionPrototype);
    if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
        size_t list_mark = begin_node();
        TokenIndex list_first = position;
        add_token();
        {
            /* [temp.res]/5: a parameter-declaration in a
               requirement-parameter-list */
            FlagSet implicit(parameters_implicit_typename, true);
            parameter_declaration_clause();
        }
        if (failed())
            return 0;
        /* [expr.prim.req]/? [impl.clang] as clang reads it: "varargs not
           allowed in requires expression" (a local parameter is an object, and
           the ellipsis declares none) */
        if (at(PreprocessingOpOrPunc::RightParenthesis) &&
            is_operator(tokens[position - 1], PreprocessingOpOrPunc::Ellipsis))
            return violates_whatever_the_names(
                "no ellipsis in a requirement-parameter-list", "expr.prim.req",
                position - 1);
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to close the requirement-parameter-list",
                            "expr.prim.req");
        finish_node(SyntaxKind::RequirementParameterList, list_mark,
                    list_first);
    }
    size_t body_mark = begin_node();
    TokenIndex body_first = position;
    if (!accept(PreprocessingOpOrPunc::LeftBrace))
        return expected("'{' to begin the requirement-body", "expr.prim.req");
    size_t seq_mark = begin_node();
    TokenIndex seq_first = position;
    unsigned count = 0;
    while (!at(PreprocessingOpOrPunc::RightBrace)) {
        if (at_end())
            return expected("'}' to end the requirement-body", "expr.prim.req");
        requirement();
        if (failed())
            return 0;
        count++;
    }
    if (!count)
        return expected("a requirement", "expr.prim.req");
    if (count > 1)
        finish_node(SyntaxKind::RequirementSeq, seq_mark, seq_first);
    add_token(); /* } */
    finish_node(SyntaxKind::RequirementBody, body_mark, body_first);
    return finish_node(SyntaxKind::RequiresExpression, mark, first);
}

/*
 *     requirement:
 *         simple-requirement
 *         type-requirement
 *         compound-requirement
 *         nested-requirement
 *
 *     simple-requirement:
 *         expression ;
 *
 *     type-requirement:
 *         typename nested-name-specifier_opt type-name ;
 *
 *     compound-requirement:
 *         { expression } noexcept_opt return-type-requirement_opt ;
 *
 *     return-type-requirement:
 *         -> type-constraint
 *
 *     nested-requirement:
 *         requires constraint-expression ;
 *
 * Which one by the first token: requires begins a nested-requirement, {
 * a compound-requirement, typename a type-requirement when ; follows the
 * name (else it is a simple-requirement whose expression begins with a
 * typename-specifier, typename T::type{}).
 */
/* [expr.prim.req] */
NodeIndex Parser::requirement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(StandardKeyword::Requires)) {
        add_token();
        binary_expression(0);
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::Semicolon))
            return expected("';' after the nested-requirement",
                            "expr.prim.req.nested");
        return finish_node(SyntaxKind::NestedRequirement, mark, first);
    }
    if (at(PreprocessingOpOrPunc::LeftBrace)) {
        add_token();
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightBrace))
            return expected("'}' after the expression",
                            "expr.prim.req.compound");
        accept(StandardKeyword::Noexcept);
        if (at(PreprocessingOpOrPunc::Arrow)) {
            size_t return_mark = begin_node();
            TokenIndex return_first = position;
            add_token();
            unsigned length = 0;
            if (!type_constraint_follows(0, &length))
                return expected("a type-constraint after '->'",
                                "expr.prim.req.compound");
            type_constraint();
            if (failed())
                return 0;
            finish_node(SyntaxKind::ReturnTypeRequirement, return_mark,
                        return_first);
        }
        if (!accept(PreprocessingOpOrPunc::Semicolon))
            return expected("';' after the compound-requirement",
                            "expr.prim.req.compound");
        return finish_node(SyntaxKind::CompoundRequirement, mark, first);
    }
    if (at(StandardKeyword::Typename)) {
        TentativeParse attempt(*this);
        add_token();
        ScopeIndex scope = 0;
        bool known = false;
        nested_name_specifier(&scope, &known);
        if (!failed() && at(StandardKeyword::Template))
            add_token();
        if (!failed() && at_identifier()) {
            size_t name_mark = begin_node();
            TokenIndex name_first = position;
            uint32_t name = tokens.identifier(position);
            add_token();
            NameKind kind = NameKind::NotDeclared;
            if (!known)
                kind = NameKind::TemplateName;
            else if (scope == names.current())
                kind = names.lookup_unqualified(name);
            else
                kind = names.lookup_qualified(scope, name);
            if (at(PreprocessingOpOrPunc::Less) && is_template_kind(kind))
                template_id_rest(name_mark, name_first,
                                 SyntaxKind::SimpleTemplateId);
            if (!failed() && accept(PreprocessingOpOrPunc::Semicolon)) {
                attempt.commit();
                return finish_node(SyntaxKind::TypeRequirement, mark, first);
            }
        }
    }
    expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the simple-requirement",
                        "expr.prim.req.simple");
    return finish_node(SyntaxKind::SimpleRequirement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
