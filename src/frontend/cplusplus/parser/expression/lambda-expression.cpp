/*
 * lambda-expression.cpp: [expr.prim.lambda] Lambda expressions, with
 * [expr.prim.lambda.capture].
 *
 *     lambda-expression:
 *         lambda-introducer lambda-declarator_opt compound-statement
 *         lambda-introducer < template-parameter-list > requires-clause_opt lambda-declarator_opt compound-statement
 *
 *     lambda-introducer:
 *         [ lambda-capture_opt ]
 *
 *     lambda-declarator:
 *         ( parameter-declaration-clause ) decl-specifier-seq_opt
 *             noexcept-specifier_opt attribute-specifier-seq_opt trailing-return-type_opt requires-clause_opt
 *
 *     lambda-capture:
 *         capture-default
 *         capture-list
 *         capture-default , capture-list
 *
 *     capture-default:
 *         &
 *         =
 *
 *     capture-list:
 *         capture
 *         capture-list , capture
 *
 *     capture:
 *         simple-capture
 *         init-capture
 *
 *     simple-capture:
 *         identifier ..._opt
 *         & identifier ..._opt
 *         this
 *         * this
 *
 *     init-capture:
 *         ..._opt identifier initializer
 *         & ..._opt identifier initializer
 *
 * The template-parameter-list, the requires-clause and the packs (...) are
 * P7's.  Lambdas are C++11's (N2927), init-captures C++14's (N3648),
 * * this C++17's (P0018R3) and constexpr in the lambda-declarator C++17's
 * (P0170R1); in an earlier edition each is clang's extension, P9's, as is
 * C++23's lambda-declarator without its parameters (P1102R2: [] mutable
 * { }).
 *
 * Scopes: [basic.scope.param]/1, "A function parameter (including one
 * appearing in a lambda-declarator) ... has function parameter scope", so
 * the parameters are seen in the compound-statement as a function's; and
 * [expr.prim.lambda.capture]/6: an init-capture "behaves as if it declares
 * and explicitly captures a variable of the form "auto init-capture ;"
 * whose declarative region is the lambda-expression's compound-statement",
 * so the init-captures are declared in a scope around the parameters and
 * the compound-statement.  An init-capture's initializer is the enclosing
 * context's ([expr.prim.lambda.capture]/6: "the initializer ... is
 * evaluated in the context where the lambda-expression appears"), so the
 * name is declared after it.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::lambda_expression()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    size_t mark = begin_node();
    TokenIndex first = position;
    DeclarativeRegion captures(names, ScopeKind::Block);
    lambda_introducer();
    if (failed())
        return 0;
    /* lambda-introducer < template-parameter-list > requires-clause_opt
       lambda-declarator compound-statement (P0428R2, C++20) */
    /* (what is declared in a lambda of no template-parameter-list and no
       placeholder parameter is no template's: lambda_declarator) */
    DeclarativeRegion template_parameters(names, ScopeKind::Block);
    if (at(PreprocessingOpOrPunc::Less)) {
        names.make_template(names.current());
        /* [ext:clang_lambda_template_parameters] */
        if (!b.has(LanguageFeature::LambdaTemplateParameters) &&
            !b.has(Extension::ClangLambdaTemplateParameters))
            return beyond_this_step();
        add_token();
        {
            FlagSet closing(greater_is_operator, false);
            if (at_closing_angle())
                return expected("a template-parameter", "expr.prim.lambda");
            template_parameter_list();
            if (failed())
                return 0;
        }
        if (!accept_closing_angle())
            return expected("'>' to end the template-parameter-list",
                            "expr.prim.lambda");
        if (at(StandardKeyword::Requires)) {
            requires_clause(/*of_lambda=*/true);
            if (failed())
                return 0;
        }
    }
    ScopeIndex enclosing = names.current();
    /* [ext:clang_lambda_attributes] P2173R1: attributes before the
       lambda-declarator or compound-statement appertain to the function
       call operator */
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
        ScopeIndex parameters = 0;
        lambda_declarator(&parameters);
        if (failed())
            return 0;
        names.reenter(parameters);
    } else if (at(StandardKeyword::Mutable) || at(StandardKeyword::Constexpr) ||
               at(StandardKeyword::Consteval) || at(StandardKeyword::Static) ||
               at(StandardKeyword::Noexcept) ||
               at(PreprocessingOpOrPunc::Arrow)) {
        /* P1102R2 (C++23): decl-specifiers, a noexcept-specifier or a
           trailing-return-type with no parameters */
        ScopeIndex parameters = 0;
        lambda_declarator(&parameters);
        if (failed())
            return 0;
        names.reenter(parameters);
    } else if (!at(PreprocessingOpOrPunc::LeftBrace)) {
        /* P1102R2 (C++23): attributes with no parameters */
        return beyond_this_step();
    }
    if (!at(PreprocessingOpOrPunc::LeftBrace)) {
        names.reenter(enclosing);
        return expected("'{' to begin the lambda's compound-statement",
                        "expr.prim.lambda");
    }
    compound_statement();
    names.reenter(enclosing);
    if (failed())
        return 0;
    return finish_node(SyntaxKind::LambdaExpression, mark, first);
}

/*
 * [ext:clang_blocks] a block literal (clang Language Extensions, Blocks):
 *
 *     primary-expression:
 *         clang-block-literal
 *
 *     clang-block-literal:
 *         ^ attribute-specifier-seq_opt lambda-declarator_opt compound-statement
 *
 * whose lambda-declarator is ( parameter-declaration-clause ) and GNU
 * attributes; a written return type (^ int (int x) {...}) is not parsed
 * yet.  Its parameters are in scope in the compound-statement.
 */
NodeIndex Parser::clang_block_literal()
{
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* ^ */
    attribute_specifier_seq();
    if (failed())
        return {};
    ScopeIndex enclosing = names.current();
    if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
        size_t declarator_mark = begin_node();
        TokenIndex declarator_first = position;
        ScopeIndex parameters = names.enter(ScopeKind::FunctionPrototype);
        add_token(); /* ( */
        parameter_declaration_clause();
        if (failed()) {
            names.reenter(enclosing);
            return {};
        }
        if (!accept(PreprocessingOpOrPunc::RightParenthesis)) {
            names.reenter(enclosing);
            return expected("')' to close the block's parameters", "ext.clang");
        }
        gnu_attributes_opt();
        if (failed()) {
            names.reenter(enclosing);
            return {};
        }
        finish_node(SyntaxKind::LambdaDeclarator, declarator_mark,
                    declarator_first);
        names.reenter(parameters);
    }
    if (!at(PreprocessingOpOrPunc::LeftBrace)) {
        names.reenter(enclosing);
        return beyond_this_step();
    }
    compound_statement();
    names.reenter(enclosing);
    if (failed())
        return {};
    return finish_node(SyntaxKind::ClangBlockLiteral, mark, first);
}

NodeIndex Parser::lambda_introducer()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* [ */
    if (!at(PreprocessingOpOrPunc::RightBracket)) {
        lambda_capture();
        if (failed())
            return 0;
    }
    if (!accept(PreprocessingOpOrPunc::RightBracket))
        return expected("']' to end the lambda-introducer", "expr.prim.lambda");
    return finish_node(SyntaxKind::LambdaIntroducer, mark, first);
}

/*
 * A capture-default is & or = alone: & before an identifier is a
 * simple-capture's or init-capture's.  One capture alone passes through,
 * and so does a capture-list alone.
 */
NodeIndex Parser::lambda_capture()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool capture_default = false;
    if (at(PreprocessingOpOrPunc::Equal) ||
        (at(PreprocessingOpOrPunc::Ampersand) &&
         (at(PreprocessingOpOrPunc::Comma, 1) ||
          at(PreprocessingOpOrPunc::RightBracket, 1)))) {
        add_token();
        capture_default = true;
        if (!accept(PreprocessingOpOrPunc::Comma))
            return 0;
    }
    size_t list_mark = begin_node();
    TokenIndex list_first = position;
    unsigned count = 0;
    for (;;) {
        capture();
        if (failed())
            return 0;
        count++;
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
    }
    if (count > 1)
        finish_node(SyntaxKind::CaptureList, list_mark, list_first);
    if (!capture_default)
        return 0;
    return finish_node(SyntaxKind::LambdaCapture, mark, first);
}

/*
 * Which capture it is follows from its first tokens: this, * this, & or an
 * identifier, then an initializer for an init-capture (=, ( or {).  An
 * identifier alone passes through.
 */
NodeIndex Parser::capture()
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(StandardKeyword::This)) {
        add_token();
        return 0;
    }
    if (at(PreprocessingOpOrPunc::Star) && at(StandardKeyword::This, 1)) {
        if (!b.has(LanguageFeature::StarThisCapture))
            return beyond_this_step();
        add_token();
        add_token();
        return finish_node(SyntaxKind::SimpleCapture, mark, first);
    }
    bool reference = accept(PreprocessingOpOrPunc::Ampersand);
    /* init-capture: &_opt ... identifier initializer (P0780R2, C++20) */
    bool init_pack = false;
    if (at(PreprocessingOpOrPunc::Ellipsis)) {
        if (!b.has(LanguageFeature::InitCapturePacks))
            return beyond_this_step();
        add_token();
        init_pack = true;
    }
    if (!at_identifier())
        return expected("a capture", "expr.prim.lambda.capture");
    uint32_t name = tokens.identifier(position);
    add_token();
    /* simple-capture ... : a pack expansion ([temp.variadic]/5) */
    if (!init_pack && at(PreprocessingOpOrPunc::Ellipsis)) {
        add_token();
        return finish_node(SyntaxKind::SimpleCapture, mark, first);
    }
    if (init_pack && !at(PreprocessingOpOrPunc::Equal) &&
        !at(PreprocessingOpOrPunc::LeftParenthesis) &&
        !at(PreprocessingOpOrPunc::LeftBrace))
        return expected("an initializer after the init-capture pack",
                        "expr.prim.lambda.capture");
    if (at(PreprocessingOpOrPunc::Equal) ||
        at(PreprocessingOpOrPunc::LeftParenthesis) ||
        at(PreprocessingOpOrPunc::LeftBrace)) {
        if (!b.has(LanguageFeature::InitCaptures))
            return beyond_this_step();
        initializer();
        if (failed())
            return 0;
        /* (an ellipsis after the initializer: analysis says where it goes) */
        if (at(PreprocessingOpOrPunc::Ellipsis))
            add_token();
        names.declare(name, NameKind::Other);
        return finish_node(SyntaxKind::InitCapture, mark, first);
    }
    if (!reference)
        return 0;
    return finish_node(SyntaxKind::SimpleCapture, mark, first);
}

/*
 * [expr.prim.lambda]/3: "In the decl-specifier-seq of the
 * lambda-declarator, each decl-specifier shall be one of mutable,
 * constexpr, or consteval."  A C++11 or C++14 lambda-declarator has an
 * exception-specification where C++20's has the noexcept-specifier
 * (noexcept-specifier.cpp reads both).  *parameters: the function parameter
 * scope, which the compound-statement continues.
 */
NodeIndex Parser::lambda_declarator(ScopeIndex *parameters)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    size_t mark = begin_node();
    TokenIndex first = position;
    ScopeIndex enclosing = names.current();
    *parameters = names.enter(ScopeKind::FunctionPrototype);
    /* P1102R2 (C++23): the parentheses may be left out when no
       parameter-declaration-clause follows */
    if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
        add_token(); /* ( */
        {
            /* [temp.res]/5: a parameter-declaration in a lambda-declarator */
            FlagSet implicit(parameters_implicit_typename, true);
            /* C++23's explicit object parameter, this auto self */
            explicit_object_clause = true;
            bool placeholder = false;
            parameter_declaration_clause(placeholder);
            /* [expr.prim.lambda.closure]/3: a generic lambda's function call
               operator is a template */
            if (placeholder)
                names.make_template(enclosing);
        }
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to close the lambda's parameters",
                            "expr.prim.lambda");
    }
    /* [ext:gnu_attributes] right after the parameters, as clang */
    gnu_attributes_opt();
    if (failed())
        return 0;
    size_t specifiers_mark = begin_node();
    TokenIndex specifiers_first = position;
    unsigned specifiers = 0;
    /* [dcl.spec]/2: "each decl-specifier shall appear at most once in a
       complete decl-specifier-seq" */
    bool seen_mutable = false, seen_constexpr = false, seen_consteval = false,
         seen_static = false;
    for (;;) {
        Optional<bool &> seen;
        if (at(StandardKeyword::Mutable)) {
            seen = seen_mutable;
        } else if (at(StandardKeyword::Consteval)) {
            seen = seen_consteval;
        } else if (at(StandardKeyword::Constexpr)) {
            if (!b.has(LanguageFeature::ConstexprLambdas))
                return beyond_this_step();
            seen = seen_constexpr;
        } else if (at(StandardKeyword::Static)) {
            /* P1169R4 (C++23): static; the analysis has no rules for it */
            seen = seen_static;
        } else {
            break;
        }
        if (*seen)
            return violates("each decl-specifier at most once", "dcl.spec",
                            position);
        *seen = true;
        add_token();
        specifiers++;
    }
    if (specifiers > 1)
        finish_node(SyntaxKind::DeclSpecifierSeq, specifiers_mark,
                    specifiers_first);
    if (at(StandardKeyword::Noexcept))
        noexcept_specifier();
    else if (at(StandardKeyword::Throw))
        dynamic_exception_specification();
    if (failed())
        return 0;
    attribute_specifier_seq(true);
    if (failed())
        return 0;
    if (at(PreprocessingOpOrPunc::Arrow)) {
        trailing_return_type();
        if (failed())
            return 0;
    }
    if (at(StandardKeyword::Requires)) {
        requires_clause();
        if (failed())
            return 0;
    }
    names.reenter(enclosing);
    return finish_node(SyntaxKind::LambdaDeclarator, mark, first);
}

} // namespace cplusplus

} // extern "C++"
