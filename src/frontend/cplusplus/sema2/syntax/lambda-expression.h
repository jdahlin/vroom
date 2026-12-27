/*
 * lambda-expression.h: [expr.prim.lambda] as the rules read it (syntax.h).
 */
#pragma once

#include "syntax.h"

namespace cplusplus::sema2::syntax
{

/*
 * [expr.prim.lambda.capture]/1:
 *
 *     capture:
 *         simple-capture
 *         init-capture
 *     simple-capture:
 *         identifier ..._opt
 *         & identifier ..._opt
 *         this
 *         * this
 *     init-capture:
 *         ..._opt identifier initializer
 *         & ..._opt identifier initializer
 *
 * one capture's parts ({} for each absent)
 */
struct CaptureParts {
    SyntaxElement written, identifier, ellipsis;
    Initializer initializer;
    bool reference = false;
    bool this_ = false;
    bool star = false;
    /* the ellipsis is after the initializer */
    bool misplaced = false;
};

inline CaptureParts capture_parts(SyntaxElement written)
{
    CaptureParts parts{.written = written};
    if (written.is(StandardKeyword::This)) {
        parts.this_ = true;
        return parts;
    }
    if (written.is_token()) {
        parts.identifier = written;
        return parts;
    }
    for (SyntaxElement e : SyntaxRef(written).elements()) {
        if (e.is(PreprocessingOpOrPunc::Ampersand))
            parts.reference = true;
        else if (e.is(PreprocessingOpOrPunc::Star))
            parts.star = true;
        else if (e.is(StandardKeyword::This))
            parts.this_ = true;
        else if (e.is(PreprocessingOpOrPunc::Ellipsis)) {
            parts.ellipsis = e;
            parts.misplaced = static_cast<bool>(parts.initializer);
        } else if (e.is_identifier())
            parts.identifier = e;
        else if (!e.is_token())
            parts.initializer = Initializer(e);
    }
    return parts;
}

/*
 *     lambda-introducer:
 *         [ lambda-capture_opt ]
 *     lambda-capture:
 *         capture-default
 *         capture-list
 *         capture-default , capture-list
 *
 * its captures, in order; its capture-default (none: {})
 */
template <typename Out>
SyntaxElement lambda_captures(SyntaxRef written, Out *out)
{
    SyntaxElement capture_default;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::Equal) ||
            e.is(PreprocessingOpOrPunc::Ampersand)) {
            capture_default = e;
        } else if (!e.is_token() && (e.kind() == SyntaxKind::LambdaCapture ||
                                     e.kind() == SyntaxKind::CaptureList)) {
            SyntaxElement inner = lambda_captures(SyntaxRef(e), out);
            if (inner)
                capture_default = inner;
        } else if (!e.is_token() || e.is_identifier() ||
                   e.is(StandardKeyword::This)) {
            out->append(capture_parts(e));
        }
    }
    return capture_default;
}

/*
 * [expr.prim.lambda]/3: the decl-specifiers of a lambda-declarator:
 * mutable, constexpr, consteval, and C++23's static
 */
struct LambdaSpecifiers {
    SyntaxElement mutable_, constexpr_, consteval_, static_;
    /* a dynamic-exception-specification */
    SyntaxElement throws;
    /* the parenthesis that opens its parameter list */
    SyntaxElement parameters;
};

inline void lambda_specifiers(SyntaxRef written, LambdaSpecifiers *out)
{
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftParenthesis))
            out->parameters = e;
        else if (e.is(StandardKeyword::Mutable))
            out->mutable_ = e;
        else if (e.is(StandardKeyword::Constexpr))
            out->constexpr_ = e;
        else if (e.is(StandardKeyword::Consteval))
            out->consteval_ = e;
        else if (e.is(StandardKeyword::Static))
            out->static_ = e;
        else if (!e.is_token() && e.kind() == SyntaxKind::DeclSpecifierSeq)
            lambda_specifiers(SyntaxRef(e), out);
        else if (!e.is_token() &&
                 e.kind() == SyntaxKind::DynamicExceptionSpecification)
            out->throws = e;
    }
}

/* [dcl.fct]/2: a parameter whose declarator has a trailing-return-type: its
   auto is that function's */
inline bool has_trailing_return(ParameterDeclaration written)
{
    SyntaxElement d = parameter_declaration_parts(written).declarator;
    return d && !d.is_token() &&
           (TrailingReturnDeclarator::accepts(d.kind()) ||
            TrailingAbstractDeclarator::accepts(d.kind()));
}

/* [dcl.spec.auto]/2: a parameter-declaration's decl-specifier auto, whose
   parameter makes a generic lambda or an abbreviated function template */
inline SyntaxElement placeholder_parameter(ParameterDeclaration written)
{
    SyntaxElement found;
    if (has_trailing_return(written))
        return found;
    for (SyntaxElement e : decl_specifiers(written.decl_specifier_seq()))
        if (e.is(StandardKeyword::Auto) ||
            (!e.is_token() && e.kind() == SyntaxKind::PlaceholderTypeSpecifier))
            found = e;
    return found;
}

/* [temp.param]/1: a template-parameter without a type-constraint */
inline bool unconstrained(TemplateParameter written)
{
    if (!TypeParameter::accepts(written.kind()))
        return true;
    bool keyword = false;
    for (SyntaxElement e : TypeParameter(SyntaxElement(written)).elements())
        keyword = keyword || e.is(StandardKeyword::Class) ||
                  e.is(StandardKeyword::Typename);
    return keyword;
}

} // namespace cplusplus::sema2::syntax
