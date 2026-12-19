/*
 * Readers over the syntax views that the analysis and the mangler share:
 * the parts of a node that no one view names.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SYNTAX_PARTS_H
#define VCC_FRONTEND_CPLUSPLUS_SYNTAX_PARTS_H

#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/sema/enum-properties.h"
#include "frontend/cplusplus/syntax.h"

namespace cplusplus
{

/* the template-arguments of template-id id (a simple-template-id or a
   type-constraint's concept-name < ... >), one after another without the
   commas: the template-argument-list's, or the one argument that stands
   for it */
inline void template_arguments_written(SyntaxElement id,
                                       OwnedArray<SyntaxElement> &out)
{
    if (!id.is_node())
        return;
    SyntaxElement arguments;
    if (SimpleTemplateIdTemplateId t = id.simple_template_id().template_id())
        arguments = t.arguments();
    else if (TypeConstraintNamed c = id.type_constraint().named())
        arguments = c.arguments();
    if (!arguments)
        return;
    if (!arguments.is(SyntaxKind::TemplateArgumentList)) {
        out.append(arguments);
        return;
    }
    for (SyntaxElement x : arguments.elements())
        if (!x.is(PreprocessingOpOrPunc::Comma))
            out.append(x);
}

/* a node's children in a list, for a walk that looks behind or ahead */
inline void listed_elements(SyntaxElement node, OwnedArray<SyntaxElement> &out)
{
    for (SyntaxElement part : node.elements())
        out.append(part);
}

/* every child between a simple-template-id's < and >, the commas and
   ellipses included (a template-argument-list is one child) */
inline void between_angles(SyntaxElement id, OwnedArray<SyntaxElement> &out,
                           uint32_t from = 2)
{
    if (id.size() <= from + 1)
        return;
    uint32_t left = id.size() - from - 1;
    for (SyntaxElement part : id.elements(from)) {
        if (!left--)
            break;
        out.append(part);
    }
}

/* a binary operator's operands and operator token, of whichever of the
   binary expressions e is (logical-or to pm-expression, and the
   constraint-expressions of [temp.constr.decl]); {} for anything else */
struct BinaryParts {
    SyntaxElement left, op, right;
    explicit operator bool() const
    {
        return static_cast<bool>(op);
    }
};

template <class Binary> BinaryParts binary_parts_of(Binary b)
{
    if (!b)
        return {};
    return {b.left(), b.op(), b.right()};
}

inline BinaryParts binary_of(SyntaxElement e)
{
    if (!e.is_node())
        return {};
    switch (e.kind()) {
    case SyntaxKind::ConstraintLogicalOrExpression:
        return binary_parts_of(ConstraintDisjunction(e).binary());
    case SyntaxKind::ConstraintLogicalAndExpression:
        return binary_parts_of(ConstraintConjunction(e).binary());
    case SyntaxKind::LogicalOrExpression:
        return binary_parts_of(LogicalOrOperation(e).binary());
    case SyntaxKind::LogicalAndExpression:
        return binary_parts_of(LogicalAndOperation(e).binary());
    case SyntaxKind::InclusiveOrExpression:
        return binary_parts_of(InclusiveOrOperation(e).binary());
    case SyntaxKind::ExclusiveOrExpression:
        return binary_parts_of(ExclusiveOrOperation(e).binary());
    case SyntaxKind::AndExpression:
        return binary_parts_of(AndOperation(e).binary());
    case SyntaxKind::EqualityExpression:
        return binary_parts_of(EqualityOperation(e).binary());
    case SyntaxKind::RelationalExpression:
        return binary_parts_of(RelationalOperation(e).binary());
    case SyntaxKind::CompareExpression:
        return binary_parts_of(ThreeWayComparison(e).binary());
    case SyntaxKind::ShiftExpression:
        return binary_parts_of(ShiftOperation(e).binary());
    case SyntaxKind::AdditiveExpression:
        return binary_parts_of(AdditiveOperation(e).binary());
    case SyntaxKind::MultiplicativeExpression:
        return binary_parts_of(MultiplicativeOperation(e).binary());
    case SyntaxKind::PmExpression:
        return binary_parts_of(PointerToMemberOperation(e).binary());
    default:
        return {};
    }
}

/*
 * [dcl.enum]/1: the parts of an enum-specifier or opaque-enum-declaration,
 * whichever way the parser nested them (the enum-head node, or its parts
 * directly; an enumerator-list node, or the one enumerator):
 *
 *     enum-head: enum-key attribute-specifier-seq_opt enum-head-name_opt
 *                enum-base_opt
 *     enum-head-name: nested-name-specifier_opt identifier
 *     enumerator-list: enumerator-definition
 *                      enumerator-list , enumerator-definition
 */
struct EnumParts {
    /* an enum-specifier, or an opaque-enum-declaration: no enumerator-list */
    EnumDeclarationKind declaration = EnumDeclarationKind::Specifier;
    /* an enum-key of enum, or of enum class or enum struct */
    EnumKind kind = EnumKind::Unscoped;
    /* the enum-head-name's identifier and nested-name-specifier, or none */
    SyntaxElement identifier;
    NestedNameSpecifier qualifier;
    EnumBase base;
    /* the attribute-specifiers of the head, in order */
    OwnedArray<SyntaxElement> attributes;
    /* the { of an enum-specifier (an opaque-enum-declaration has none) */
    bool braced = false;
    /* the enumerator-definitions, without their commas */
    OwnedArray<SyntaxElement> enumerators;
    /* a part of the head that is none of the above */
    bool unexpected = false;
};

inline EnumParts enum_parts_of(SyntaxRef n)
{
    EnumParts parts;
    if (n.is(SyntaxKind::OpaqueEnumDeclaration))
        parts.declaration = EnumDeclarationKind::Opaque;
    const bool opaque = parts.declaration == EnumDeclarationKind::Opaque;
    OwnedArray<SyntaxElement> head;
    bool headed = false;
    for (SyntaxElement c : n.elements()) {
        if (parts.braced) {
            if (c.is(SyntaxKind::EnumeratorList)) {
                for (SyntaxElement item : c.elements())
                    if (!item.is(PreprocessingOpOrPunc::Comma))
                        parts.enumerators.append(item);
            } else if (!c.is(PreprocessingOpOrPunc::Comma,
                             PreprocessingOpOrPunc::RightBrace)) {
                parts.enumerators.append(c);
            }
            continue;
        }
        if (c.is(PreprocessingOpOrPunc::LeftBrace)) {
            parts.braced = true;
            continue;
        }
        /* an enum-head not followed by its { */
        if (headed)
            break;
        if (EnumHead h = c.enum_head()) {
            for (SyntaxElement part : h.elements())
                head.append(part);
            headed = true;
            continue;
        }
        head.append(c);
    }
    for (SyntaxElement c : head) {
        const bool keyword =
            c.is_token() && c.keyword() == StandardKeyword::Enum;
        const bool terminator =
            opaque && c.is(PreprocessingOpOrPunc::Semicolon);
        if (keyword || terminator)
            continue;
        if (c.is(SyntaxKind::EnumKey)) {
            parts.kind = EnumKind::Scoped;
            continue;
        }
        if (c.is(SyntaxKind::EnumBase)) {
            parts.base = EnumBase(c);
            continue;
        }
        if (c.is_identifier()) {
            parts.identifier = c;
            continue;
        }
        if (EnumHeadName named = c.enum_head_name();
            !opaque && named && named.nested_name_specifier() &&
            named.identifier()) {
            parts.qualifier = named.nested_name_specifier();
            parts.identifier = named.identifier();
            continue;
        }
        if (c.is(SyntaxKind::AttributeSpecifierSeq,
                 SyntaxKind::AttributeSpecifier, SyntaxKind::AlignmentSpecifier,
                 SyntaxKind::GnuAttributeSpecifier))
            parts.attributes.append(c);
        else
            parts.unexpected = true;
    }
    return parts;
}

} // namespace cplusplus

#endif
