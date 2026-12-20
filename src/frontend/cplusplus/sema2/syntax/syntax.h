/*
 * syntax.h: the parse as sema2's rules read it (doc/PLAN-sema2.md).
 *
 * The grammar views of syntax-views.inc under the name `syntax::`, so that a
 * rule says syntax::Statement for what was written and Statement for what
 * it means.  Where the views do not yet tell an alternative's parts apart,
 * a reader below names the production it reads; each moves into the views
 * (syntax.h's SyntaxExtra) as they grow.
 */
#pragma once

#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/syntax.h"

namespace cplusplus::sema2::syntax
{

/* the syntax views sema2 names as syntax::X */
using cplusplus::ClassHead;
using cplusplus::ClassSpecifier;
using cplusplus::CompoundStatement;
using cplusplus::Declaration;
using cplusplus::DeclarationSeq;
using cplusplus::Declarator;
using cplusplus::DeclSpecifierSeq;
using cplusplus::ElaboratedClassSpecifier;
using cplusplus::Expression;
using cplusplus::FunctionBody;
using cplusplus::FunctionDefinition;
using cplusplus::Jump;
using cplusplus::MemberSimpleDeclaration;
using cplusplus::NamedNamespaceDefinition;
using cplusplus::NestedNamespaceDefinition;
using cplusplus::ParameterDeclaration;
using cplusplus::ParametersAndQualifiers;
using cplusplus::SimpleDeclaration;
using cplusplus::Statement;
using cplusplus::TemplateDeclaration;
using cplusplus::TemplateHead;
using cplusplus::TemplateParameter;
using cplusplus::TranslationUnit;
using cplusplus::TypeParameter;

/*
 * [stmt.jump]/1:
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 *
 * the keyword
 */
inline StandardKeyword jump_keyword(Jump jump)
{
    return jump[0].keyword();
}
/* return's expr-or-braced-init-list, {} without one */
inline SyntaxElement return_operand(Jump jump)
{
    if (jump.size() == 3)
        return jump[1];
    return {};
}

/* [dcl.decl]/4:
 *     noptr-declarator:
 *         noptr-declarator parameters-and-qualifiers
 * its noptr-declarator */
inline SyntaxElement declarator_before_parameters(SuffixedDeclarator d)
{
    return d[0];
}

/*
 * [dcl.pre]/1:
 *
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *
 * the init-declarator-list ({} without one): the element after the
 * decl-specifier-seq
 */
inline SyntaxElement init_declarator_list(SimpleDeclaration d)
{
    bool after_specifiers = false;
    for (SyntaxElement e : d.elements()) {
        if (after_specifiers && !e.is(PreprocessingOpOrPunc::Semicolon))
            return e;
        after_specifiers = e.is(SyntaxKind::DeclSpecifierSeq);
    }
    return {};
}

/*
 * [dcl.fct]/3:
 *
 *     parameter-declaration-clause:
 *         parameter-declaration-list_opt ..._opt
 *         parameter-declaration-list , ...
 *
 * the parameter-declarations of a node of the clause (the parse gives a
 * clause or list of one as its parameter-declaration), in order; true when
 * the clause ends in the ellipsis
 */
inline bool parameter_declarations(SyntaxRef clause,
                                   OwnedArray<SyntaxElement> *out)
{
    bool variadic = false;
    for (SyntaxElement e : clause.elements()) {
        if (e.is(PreprocessingOpOrPunc::Ellipsis))
            variadic = true;
        else if (e.is(SyntaxKind::ParameterDeclaration))
            out->append(e);
        else if (e.is(SyntaxKind::ParameterDeclarationClause) ||
                 e.is(SyntaxKind::ParameterDeclarationList))
            variadic |= parameter_declarations(SyntaxRef(e), out);
    }
    return variadic;
}

/* the items of a comma-separated list node (init-declarator-list,
   member-declarator-list, ...), in order, without the commas */
inline void list_items(SyntaxRef list, OwnedArray<SyntaxElement> *out)
{
    for (SyntaxElement e : list.elements())
        if (!e.is(PreprocessingOpOrPunc::Comma))
            out->append(e);
}

/*
 * [dcl.decl]/1:
 *
 *     init-declarator-list:
 *         init-declarator
 *         init-declarator-list , init-declarator
 *
 * its init-declarators, in order (a list of one is the init-declarator)
 */
inline void init_declarators(SyntaxElement list, OwnedArray<SyntaxElement> *out)
{
    if (!list.is(SyntaxKind::InitDeclaratorList)) {
        out->append(list);
        return;
    }
    list_items(SyntaxRef(list), out);
}

/*
 * [dcl.decl]/1:
 *
 *     init-declarator:
 *         declarator initializer_opt
 *         declarator requires-clause
 *
 * its parts (a declarator alone is the init-declarator)
 */
struct InitDeclaratorParts {
    SyntaxElement declarator, initializer, requires_clause;
};
inline InitDeclaratorParts init_declarator_parts(SyntaxElement d)
{
    if (!d.is(SyntaxKind::InitDeclarator))
        return {.declarator = d, .initializer = {}, .requires_clause = {}};
    InitDeclaratorParts parts{
        .declarator = d[0], .initializer = {}, .requires_clause = {}};
    if (d.size() > 1 && d[1].is(SyntaxKind::RequiresClause))
        parts.requires_clause = d[1];
    else if (d.size() > 1)
        parts.initializer = d[1];
    return parts;
}

/*
 * [dcl.init]/1:
 *
 *     brace-or-equal-initializer:
 *         = initializer-clause
 *         braced-init-list
 *
 * the initializer-clause after =, {} for another form
 */
inline SyntaxElement equal_initializer_clause(SyntaxElement initializer)
{
    if (initializer.is(SyntaxKind::BraceOrEqualInitializer) &&
        initializer.size() == 2 &&
        initializer[0].is(PreprocessingOpOrPunc::Equal))
        return initializer[1];
    return {};
}

/*
 * [namespace.def]/1:
 *
 *     named-namespace-definition:
 *         'inline'_opt 'namespace' attribute-specifier-seq_opt identifier '{' namespace-body '}'
 *     namespace-body:
 *         declaration-seq_opt
 *
 * the leading inline, the attribute-specifier-seq ({} without one), and
 * the declarations of the namespace-body (none for an empty one)
 */
inline bool namespace_is_inline(SyntaxRef definition)
{
    return definition[0].is(StandardKeyword::Inline);
}
inline SyntaxElement namespace_attributes(SyntaxRef definition)
{
    for (SyntaxElement e : definition.elements())
        if (e.is(SyntaxKind::AttributeSpecifierSeq))
            return e;
    return {};
}
inline Optional<DeclarationSeq> namespace_declarations(SyntaxRef definition)
{
    for (SyntaxElement e : definition.elements())
        if (e.is(SyntaxKind::DeclarationSeq))
            return DeclarationSeq(e);
    return none_value;
}

/*
 * [namespace.def]/1:
 *
 *     nested-namespace-definition:
 *         'namespace' enclosing-namespace-specifier '::' 'inline'_opt identifier '{' namespace-body '}'
 *     enclosing-namespace-specifier:
 *         identifier
 *         enclosing-namespace-specifier '::' 'inline'_opt identifier
 *
 * its namespaces, outermost first: each identifier and whether inline
 * precedes it
 */
struct NestedNamespace {
    SyntaxElement identifier;
    bool inline_;
};
inline void nested_namespaces(SyntaxRef written,
                              OwnedArray<NestedNamespace> *out)
{
    bool inline_ = false;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBrace))
            return;
        if (e.is(SyntaxKind::EnclosingNamespaceSpecifier)) {
            nested_namespaces(SyntaxRef(e), out);
            continue;
        }
        if (e.is(StandardKeyword::Inline))
            inline_ = true;
        if (e.is_identifier()) {
            out->append({.identifier = e, .inline_ = inline_});
            inline_ = false;
        }
    }
}

} // namespace cplusplus::sema2::syntax
