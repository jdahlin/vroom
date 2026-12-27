/*
 * packs.h: the parts of pack-declarators, fold-expressions and template
 * template-arguments, which the views do not tell apart yet (syntax.h).
 */
#pragma once

#include "syntax.h"

namespace cplusplus::sema2::syntax
{

/* [dcl.fct]: the identifier of `... identifier` (none: unnamed) */
inline SyntaxElement pack_declarator_id(PackDeclaratorId written)
{
    SyntaxElement id;
    for (SyntaxElement e : written.elements())
        if (e.is_identifier())
            id = e;
    return id;
}

/*
 *     fold-expression:
 *         ( cast-expression fold-operator ... )
 *         ( ... fold-operator cast-expression )
 *         ( cast-expression fold-operator ... fold-operator cast-expression )
 *
 * its operators and operands in order, into `out`, the parentheses and the
 * ellipsis left out; true when the ellipsis is first
 */
inline bool fold_parts(FoldExpression written, ScratchFrame<SyntaxElement> *out)
{
    bool ellipsis_first = false;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftParenthesis) ||
            e.is(PreprocessingOpOrPunc::RightParenthesis))
            continue;
        if (e.is(PreprocessingOpOrPunc::Ellipsis))
            ellipsis_first = out->empty();
        else
            out->append(e);
    }
    return ellipsis_first;
}

/* a fold-expression's ellipsis */
inline SyntaxElement fold_ellipsis(FoldExpression written)
{
    for (SyntaxElement e : written.elements())
        if (e.is(PreprocessingOpOrPunc::Ellipsis))
            return e;
    return {};
}

/* the id-expression in `written`, a type-id or an expression of it alone */
inline SyntaxElement id_expression_in(SyntaxElement written)
{
    SyntaxElement at = written;
    while (!at.is_token() && !QualifiedId::accepts(at.kind()) &&
           !SimpleTypeName::accepts(at.kind()) &&
           !SimpleTemplateId::accepts(at.kind())) {
        SyntaxElement only;
        uint32_t count = 0;
        for (SyntaxElement e : SyntaxRef(at).elements())
            if (!e.is(PreprocessingOpOrPunc::Ellipsis) && count++ == 0)
                only = e;
        /* (a type-id `arg::Holder` is its specifier's two elements) */
        if (count != 1)
            return at;
        at = only;
    }
    return at;
}

/* the id-expression E of `written`, a postfix-expression E ( ), which is a
   function type's type-id too where E names a type (none: another form) */
inline SyntaxElement called_without_arguments(SyntaxElement written)
{
    if (written.is_token() || !written.is(SyntaxKind::PostfixExpression))
        return {};
    SyntaxElement called, last;
    uint32_t count = 0;
    for (SyntaxElement e : SyntaxRef(written).elements()) {
        if (count++ == 0)
            called = e;
        else if (!e.is(PreprocessingOpOrPunc::LeftParenthesis) &&
                 !e.is(PreprocessingOpOrPunc::RightParenthesis))
            return {};
        last = e;
    }
    if (count != 3 || !last.is(PreprocessingOpOrPunc::RightParenthesis) ||
        called.is_token() || !QualifiedId::accepts(called.kind()))
        return {};
    return called;
}

/* the nested-name-specifier and identifier, or simple-template-id, of `id`, a
   qualified-id or a simple-type-specifier (empty: another form) */
struct QualifiedName {
    SyntaxElement nested, identifier;
    SimpleTemplateId template_id;
};
inline QualifiedName qualified_name(SyntaxElement id)
{
    QualifiedName parts;
    for (SyntaxElement e : SyntaxRef(id).elements()) {
        if (e.is_identifier())
            parts.identifier = e;
        else if (!e.is_token() && NestedNameSpecifier::accepts(e.kind()))
            parts.nested = e;
        else if (!e.is_token() && SimpleTemplateId::accepts(e.kind()))
            parts.template_id = SimpleTemplateId(e);
    }
    return parts;
}

} // namespace cplusplus::sema2::syntax
