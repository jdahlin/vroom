/*
 * new-expression.h: [expr.new], [expr.delete] and [expr.prim.id.dtor] as
 * the rules read them (syntax.h).
 */
#pragma once

#include "syntax.h"

namespace cplusplus::sema2::syntax
{

/*
 * [expr.new]/1:
 *
 *     new-expression:
 *         ::_opt new new-placement_opt new-type-id new-initializer_opt
 *         ::_opt new new-placement_opt ( type-id ) new-initializer_opt
 *
 * its new-initializer is `parenthesized` or `braced`, or neither
 */
struct NewExpressionParts {
    bool global = false;
    NewPlacement placement;
    NewTypeId new_type_id;
    SyntaxElement type_id;
    SyntaxElement parenthesized, braced;
};
inline NewExpressionParts new_expression_parts(NewExpression written)
{
    NewExpressionParts parts;
    for (SyntaxElement e : SyntaxRef(written).elements()) {
        if (e.is(PreprocessingOpOrPunc::ColonColon))
            parts.global = true;
        if (e.is_token())
            continue;
        if (NewPlacement::accepts(e.kind()))
            parts.placement = NewPlacement(e);
        else if (NewTypeId::accepts(e.kind()))
            parts.new_type_id = NewTypeId(e);
        else if (e.is(SyntaxKind::TypeId))
            parts.type_id = e;
        else if (BracedInitList::accepts(e.kind()))
            parts.braced = e;
        else if (e.is(SyntaxKind::NewInitializer))
            parts.parenthesized = e;
    }
    return parts;
}

/* the expressions between the parentheses of a new-placement or a
   parenthesized new-initializer, in order */
template <typename Out> void parenthesized_items(SyntaxRef written, Out *out)
{
    for (SyntaxElement e : written.elements())
        if (!e.is(PreprocessingOpOrPunc::LeftParenthesis) &&
            !e.is(PreprocessingOpOrPunc::RightParenthesis))
            expression_list_items(e, out);
}

/*
 * [expr.new]/1:
 *
 *     new-type-id:
 *         type-specifier-seq new-declarator_opt
 *     new-declarator:
 *         ptr-operator new-declarator_opt
 *         noptr-new-declarator
 *     noptr-new-declarator:
 *         [ expression_opt ] attribute-specifier-seq_opt
 *         noptr-new-declarator [ constant-expression ] attribute-specifier-seq_opt
 *
 * in order: the ptr-operators, each `[ ]` (its `bound` empty when omitted)
 * and the attribute-specifier-seq after one
 */
struct NewDeclaratorPart {
    enum class Kind : uint8_t { Operator, Bracket, Attributes };
    Kind kind = Kind::Operator;
    SyntaxElement written, bound;
};
template <typename Parts>
void noptr_new_declarator_parts(NoptrNewDeclarator d, Parts *parts)
{
    SyntaxElement bracket;
    for (SyntaxElement e : SyntaxRef(d).elements()) {
        if (!e.is_token() && NoptrNewDeclarator::accepts(e.kind())) {
            noptr_new_declarator_parts(NoptrNewDeclarator(e), parts);
        } else if (!e.is_token() && AttributeSpecifierSeq::accepts(e.kind())) {
            parts->append({.kind = NewDeclaratorPart::Kind::Attributes,
                           .written = e,
                           .bound = {}});
        } else if (e.is(PreprocessingOpOrPunc::LeftBracket)) {
            bracket = e;
            parts->append({.kind = NewDeclaratorPart::Kind::Bracket,
                           .written = e,
                           .bound = {}});
        } else if (!e.is(PreprocessingOpOrPunc::RightBracket)) {
            parts->set(parts->size() - 1,
                       {.kind = NewDeclaratorPart::Kind::Bracket,
                        .written = bracket,
                        .bound = e});
        }
    }
}
template <typename Parts>
void new_declarator_parts(NewTypeId written, Parts *parts)
{
    SyntaxElement d;
    for (SyntaxElement e : SyntaxRef(written).elements())
        if (!e.is_token() && (e.is(SyntaxKind::NewDeclarator) ||
                              NoptrNewDeclarator::accepts(e.kind())))
            d = e;
    while (d) {
        if (NoptrNewDeclarator::accepts(d.kind())) {
            noptr_new_declarator_parts(NoptrNewDeclarator(d), parts);
            return;
        }
        SyntaxElement next;
        for (SyntaxElement e : d.elements()) {
            if (!e.is_token() && PtrOperator::accepts(e.kind()))
                parts->append({.kind = NewDeclaratorPart::Kind::Operator,
                               .written = e,
                               .bound = {}});
            else
                next = e;
        }
        d = next;
    }
}

/*
 * [expr.delete]/1:
 *
 *     delete-expression:
 *         ::_opt delete cast-expression
 *         ::_opt delete [ ] cast-expression
 */
struct DeleteExpressionParts {
    bool global = false;
    bool array = false;
    SyntaxElement operand;
};
inline DeleteExpressionParts delete_expression_parts(DeleteExpression written)
{
    DeleteExpressionParts parts;
    for (SyntaxElement e : SyntaxRef(written).elements()) {
        if (e.is(PreprocessingOpOrPunc::ColonColon) && !parts.operand)
            parts.global = true;
        else if (e.is(PreprocessingOpOrPunc::LeftBracket))
            parts.array = true;
        parts.operand = e;
    }
    return parts;
}

} // namespace cplusplus::sema2::syntax
