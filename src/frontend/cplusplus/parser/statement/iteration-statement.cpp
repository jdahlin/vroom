/*
 * iteration-statement.cpp: [stmt.iter] Iteration statements, with [stmt.while],
 * [stmt.do], [stmt.for] and [stmt.ranged].
 *
 *     iteration-statement:
 *         while ( condition ) statement
 *         do statement while ( expression ) ;
 *         for ( init-statement condition_opt ; expression_opt ) statement
 *         for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 *
 *     for-range-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ]
 *
 *     for-range-initializer:
 *         expr-or-braced-init-list
 *
 * Which for statement it is: the range-based one has a ':' after its last
 * ';' (scan_parenthesized).  The range-based for statement is N2930's
 * (C++11), its init-statement P0614R1's (C++20); before them they are
 * [ext.clang] clang's extensions, P9's.  The structured binding of the
 * second for-range-declaration is P5's (structured-binding.cpp analyses it);
 * for-range-initializer passes its operand on.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{

/* [stmt.iter] */
NodeIndex Parser::iteration_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    StandardKeyword k = keyword_of(peek());
    add_token();
    if (k == StandardKeyword::Do) {
        substatement();
        if (failed())
            return 0;
        if (!accept(StandardKeyword::While))
            return expected("while after the substatement of do", "stmt.do");
        if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' after while", "stmt.do");
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' after the expression", "stmt.do");
        if (!accept(PreprocessingOpOrPunc::Semicolon))
            return expected("';' after the do statement", "stmt.do");
        return finish_node(SyntaxKind::IterationStatement, mark, first);
    }
    /* [ext:clang_for_co_await] */
    bool awaits = k == StandardKeyword::For && accept(StandardKeyword::CoAwait);
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'('", "stmt.iter");
    DeclarativeRegion statement_scope(names, ScopeKind::Block);
    if (k == StandardKeyword::While) {
        condition(PreprocessingOpOrPunc::RightParenthesis);
        if (failed())
            return 0;
    } else {
        ParenthesizedParts parts = scan_parenthesized(*this);
        if (awaits && !parts.range_colon)
            return violates("for co_await only of a range-based for statement",
                            "ext.clang", position);
        if (parts.range_colon) {
            if (parts.semicolons) {
                if (!b.has(LanguageFeature::RangeForInitStatement))
                    return beyond_this_step();
                init_statement();
                if (failed())
                    return 0;
            }
            for_range_declaration();
            if (failed())
                return 0;
            /* N2930 (C++11); before it clang's extension, reported at
               the ':' ([ext:clang_later_edition_features]) */
            if (at(PreprocessingOpOrPunc::Colon) &&
                later_edition_extension(LanguageFeature::RangeBasedFor,
                                        position))
                diagnostics.issue(DiagnosticId::ExtForRange,
                                  tokens.location(position));
            if (!accept(PreprocessingOpOrPunc::Colon))
                return expected("':' after the for-range-declaration",
                                "stmt.ranged");
            if (at(PreprocessingOpOrPunc::LeftBrace)) {
                /* ([impl.clang] before C++11 too, as the range-based for
                   statement itself) */
                braced_init_list();
            } else {
                expression();
            }
            if (failed())
                return 0;
        } else {
            init_statement();
            if (failed())
                return 0;
            if (!at(PreprocessingOpOrPunc::Semicolon)) {
                condition(PreprocessingOpOrPunc::Semicolon);
                if (failed())
                    return 0;
            }
            if (!accept(PreprocessingOpOrPunc::Semicolon))
                return expected("';' after the condition", "stmt.for");
            if (!at(PreprocessingOpOrPunc::RightParenthesis)) {
                expression();
                if (failed())
                    return 0;
            }
        }
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')'", "stmt.iter");
    substatement();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::IterationStatement, mark, first);
}

/* the name is declared in the for statement's scope ([basic.scope.block]/3) */
NodeIndex Parser::for_range_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    DeclSpecifierFacts specifiers;
    decl_specifier_seq(specifiers, false);
    if (failed())
        return 0;
    if (!specifiers.node)
        return expected("a decl-specifier-seq", "stmt.iter");
    if (structured_binding_follows()) {
        /* [dcl.struct.bind] */
        structured_binding_identifiers();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::ForRangeDeclaration, mark, first,
                           SyntaxFact::StructuredBinding);
    }
    DeclaratorFacts facts;
    declarator(DeclaratorForm::Concrete, facts);
    if (failed())
        return 0;
    if (facts.name && !facts.qualified_id)
        names.declare(facts.name, NameKind::Other);
    return finish_node(SyntaxKind::ForRangeDeclaration, mark, first);
}

} // namespace cplusplus

} // extern "C++"
