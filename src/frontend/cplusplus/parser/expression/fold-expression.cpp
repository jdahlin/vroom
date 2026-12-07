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
#include "../../cplusplus-internal.h"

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
    switch (preprocessing_op_or_punc_primary(t.op_or_punc)) {
    case PreprocessingOpOrPunc::PLUS:
    case PreprocessingOpOrPunc::MINUS:
    case PreprocessingOpOrPunc::STAR:
    case PreprocessingOpOrPunc::SLASH:
    case PreprocessingOpOrPunc::PERCENT:
    case PreprocessingOpOrPunc::CARET:
    case PreprocessingOpOrPunc::AMPERSAND:
    case PreprocessingOpOrPunc::BAR:
    case PreprocessingOpOrPunc::LESS_LESS:
    case PreprocessingOpOrPunc::GREATER_GREATER:
    case PreprocessingOpOrPunc::EQUAL_EQUAL:
    case PreprocessingOpOrPunc::EXCLAMATION_EQUAL:
    case PreprocessingOpOrPunc::LESS:
    case PreprocessingOpOrPunc::GREATER:
    case PreprocessingOpOrPunc::LESS_EQUAL:
    case PreprocessingOpOrPunc::GREATER_EQUAL:
    case PreprocessingOpOrPunc::AMPERSAND_AMPERSAND:
    case PreprocessingOpOrPunc::BAR_BAR:
    case PreprocessingOpOrPunc::COMMA:
    case PreprocessingOpOrPunc::DOT_STAR:
    case PreprocessingOpOrPunc::ARROW_STAR:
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
    if (at(PreprocessingOpOrPunc::ELLIPSIS, 1))
        return true;
    /* the template argument lists opened by 'name <' and not closed yet:
       the '>' closing one is no fold-operator, as in
       (_And<is_copy_assignable<const _Tp>...>::value) ([temp.names]/3) */
    unsigned angles = 0;
    for (unsigned i = 1;; i++) {
        if (tokens.at_end(position + i))
            return false;
        const Token &t = peek(i);
        if (is_operator(t, PreprocessingOpOrPunc::RIGHT_PARENTHESIS) ||
            is_operator(t, PreprocessingOpOrPunc::RIGHT_BRACKET) ||
            is_operator(t, PreprocessingOpOrPunc::RIGHT_BRACE) ||
            is_operator(t, PreprocessingOpOrPunc::SEMICOLON))
            return false;
        if (is_operator(t, PreprocessingOpOrPunc::LEFT_PARENTHESIS) ||
            is_operator(t, PreprocessingOpOrPunc::LEFT_BRACKET) ||
            is_operator(t, PreprocessingOpOrPunc::LEFT_BRACE)) {
            unsigned end = group_end(i);
            if (end <= i + 1)
                return false;
            i = end - 1;
            continue;
        }
        /* (t < ...) is a fold: no template argument list begins with ... */
        if (is_operator(t, PreprocessingOpOrPunc::LESS) &&
            peek(i - 1).kind == TokenKind::Identifier &&
            !at(PreprocessingOpOrPunc::ELLIPSIS, i + 1)) {
            angles++;
            continue;
        }
        if (angles > 0 && is_operator(t, PreprocessingOpOrPunc::GREATER)) {
            angles--;
            continue;
        }
        if (angles > 0 &&
            is_operator(t, PreprocessingOpOrPunc::GREATER_GREATER)) {
            if (angles == 1)
                angles = 0;
            else
                angles -= 2;
            continue;
        }
        /* inside a template argument list, op ... is a pack expansion of
           a type or an expression (is_invocable_v<_Args &&...>,
           [temp.variadic]/5), not a fold */
        if (angles == 0 && is_fold_operator(t) &&
            at(PreprocessingOpOrPunc::ELLIPSIS, i + 1))
            return true;
    }
}

NodeIndex Parser::fold_expression()
{
    if (!tokens.files.behavior.has(LanguageFeature::fold_expressions))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    FlagSet greater(greater_is_operator, true);
    add_token(); /* ( */
    if (at(PreprocessingOpOrPunc::ELLIPSIS)) {
        /* ( ... fold-operator cast-expression ) */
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
            !at(PreprocessingOpOrPunc::ELLIPSIS, 1))
            return expected("a fold-operator and '...' after the "
                            "cast-expression",
                            "expr.prim.fold");
        TokenIndex op1 = position;
        add_token();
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
    if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
        return expected("')' to end the fold-expression", "expr.prim.fold");
    return finish_node(SyntaxKind::fold_expression, mark, first);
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
    if (!tokens.files.behavior.has(LanguageFeature::concepts))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    FlagSet greater(greater_is_operator, true);
    add_token(); /* requires */
    DeclarativeRegion parameters(names, ScopeKind::FunctionPrototype);
    if (at(PreprocessingOpOrPunc::LEFT_PARENTHESIS)) {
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
        if (at(PreprocessingOpOrPunc::RIGHT_PARENTHESIS) &&
            is_operator(tokens[position - 1], PreprocessingOpOrPunc::ELLIPSIS))
            return violates_whatever_the_names(
                "no ellipsis in a requirement-parameter-list", "expr.prim.req",
                position - 1);
        if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
            return expected("')' to close the requirement-parameter-list",
                            "expr.prim.req");
        finish_node(SyntaxKind::requirement_parameter_list, list_mark,
                    list_first);
    }
    size_t body_mark = begin_node();
    TokenIndex body_first = position;
    if (!accept(PreprocessingOpOrPunc::LEFT_BRACE))
        return expected("'{' to begin the requirement-body", "expr.prim.req");
    size_t seq_mark = begin_node();
    TokenIndex seq_first = position;
    unsigned count = 0;
    while (!at(PreprocessingOpOrPunc::RIGHT_BRACE)) {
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
        finish_node(SyntaxKind::requirement_seq, seq_mark, seq_first);
    add_token(); /* } */
    finish_node(SyntaxKind::requirement_body, body_mark, body_first);
    return finish_node(SyntaxKind::requires_expression, mark, first);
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
    if (at(StandardKeyword::requires_)) {
        add_token();
        binary_expression(0);
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::SEMICOLON))
            return expected("';' after the nested-requirement",
                            "expr.prim.req.nested");
        return finish_node(SyntaxKind::nested_requirement, mark, first);
    }
    if (at(PreprocessingOpOrPunc::LEFT_BRACE)) {
        add_token();
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RIGHT_BRACE))
            return expected("'}' after the expression",
                            "expr.prim.req.compound");
        accept(StandardKeyword::noexcept_);
        if (at(PreprocessingOpOrPunc::ARROW)) {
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
            finish_node(SyntaxKind::return_type_requirement, return_mark,
                        return_first);
        }
        if (!accept(PreprocessingOpOrPunc::SEMICOLON))
            return expected("';' after the compound-requirement",
                            "expr.prim.req.compound");
        return finish_node(SyntaxKind::compound_requirement, mark, first);
    }
    if (at(StandardKeyword::typename_)) {
        TentativeParse attempt(*this);
        add_token();
        ScopeIndex scope = 0;
        bool known = false;
        nested_name_specifier(&scope, &known);
        if (!failed() && at(StandardKeyword::template_))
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
            if (at(PreprocessingOpOrPunc::LESS) && is_template_kind(kind))
                template_id_rest(name_mark, name_first,
                                 SyntaxKind::simple_template_id);
            if (!failed() && accept(PreprocessingOpOrPunc::SEMICOLON)) {
                attempt.commit();
                return finish_node(SyntaxKind::type_requirement, mark, first);
            }
        }
    }
    expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::SEMICOLON))
        return expected("';' after the simple-requirement",
                        "expr.prim.req.simple");
    return finish_node(SyntaxKind::simple_requirement, mark, first);
}

} // namespace cplusplus
