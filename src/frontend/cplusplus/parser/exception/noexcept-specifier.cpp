/*
 * noexcept-specifier.cpp: [except.spec] Exception specifications, as far as a
 * declarator needs them.
 *
 *     noexcept-specifier:
 *         noexcept ( constant-expression )
 *         noexcept
 */
module;

#include <array>
#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::noexcept_specifier()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    if (accept(PreprocessingOpOrPunc::LeftParenthesis)) {
        if (collecting_members) {
            /* [class.mem]/6: a noexcept-specifier is a complete-class
               context, so its expression may name a member a later
               declaration makes (a member template, before which `<` is
               less-than until C++20): not read in the first pass over the
               member-specification, read in the second (member-declaration.cpp) */
            static constexpr PreprocessingOpOrPunc close =
                PreprocessingOpOrPunc::RightParenthesis;
            const TokenIndex skipped = position;
            const NodeIndex n = unparsed_until(&close, 1);
            if (deferring && !failed())
                defer(DeferredKind::NoexceptOperand, n, skipped);
        } else if (member_declarator_context) {
            CompleteClassContext context(names);
            constant_expression();
        } else {
            constant_expression();
        }
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to close the noexcept-specifier",
                            "except.spec");
    }
    return finish_node(SyntaxKind::NoexceptSpecifier, mark, first);
}

/*
 * C++14's [except.spec]/1:
 *
 *     dynamic-exception-specification:
 *         throw ( type-id-list_opt )
 *
 *     type-id-list:
 *         type-id ..._opt
 *         type-id-list , type-id ..._opt
 *
 * [diff.cpp14.except]/1: C++17 removed it, keeping throw ( ) as a
 * noexcept-specifier ("Remove dynamic exception specifications", P0003R5), and
 * [diff.cpp17.except]/1: C++20 removed that too ("Remove throw()
 * exception specification"), which clang still accepts in every edition,
 * without a diagnostic.  Other dynamic-exception-specifications are
 * parsed in every edition; the analysis diagnoses them as clang does
 * (DeclarationRules::dynamic_exceptions); throw ( ... ) is
 * Microsoft's in every edition.  The ... after a type-id is C++11's
 * (variadic templates), which clang accepts in C++03 too. [impl.clang]
 */
NodeIndex Parser::dynamic_exception_specification()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool empty = at(PreprocessingOpOrPunc::LeftParenthesis, 1) &&
                 at(PreprocessingOpOrPunc::RightParenthesis, 2);
    /* throw ( ... ): Microsoft's, which clang parses in every edition and
       the analysis treats as any other dynamic specification */
    bool any = at(PreprocessingOpOrPunc::LeftParenthesis, 1) &&
               at(PreprocessingOpOrPunc::Ellipsis, 2) &&
               at(PreprocessingOpOrPunc::RightParenthesis, 3);
    /* [diff.cpp17.except]/1: throw ( ) means noexcept(true) (before C++17
       it calls std::unexpected, whose default calls std::terminate) */
    if (empty) {
        add_token(); /* throw */
        add_token(); /* ( */
        add_token(); /* ) */
        return finish_node(SyntaxKind::NoexceptSpecifier, mark, first);
    }
    add_token(); /* throw */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after throw", "except.spec");
    if (any)
        add_token(); /* ... */
    else if (collecting_members &&
             !at(PreprocessingOpOrPunc::RightParenthesis)) {
        /* [class.mem]/6 (C++14's /2 names the exception-specification): a
           complete-class context, so a type-id may name a member a later
           declaration makes; the first pass over the member-specification
           only skips it, the second reads it with the class complete */
        static constexpr auto none = std::to_array<PreprocessingOpOrPunc>(
            {PreprocessingOpOrPunc::RightParenthesis});
        const TokenIndex skipped = position;
        const NodeIndex n = unparsed_until(none.data(), 1);
        if (deferring && !failed())
            defer(DeferredKind::TypeIdList, n, skipped);
    } else if (!at(PreprocessingOpOrPunc::RightParenthesis)) {
        /* ... in the second pass the class is complete */
        struct CompleteWhenMember {
            DeclaredNames &names;
            unsigned count;
            ~CompleteWhenMember()
            {
                names.complete_contexts -= count;
            }
        } complete{.names = names, .count = 0};
        if (member_declarator_context) {
            complete.count = 1;
            names.complete_contexts++;
        }
        size_t list_mark = begin_node();
        TokenIndex list_first = position;
        unsigned count = 0;
        for (;;) {
            type_id();
            if (failed())
                return 0;
            /* a pack expansion ([temp.variadic]/5), which clang accepts
               in C++03 too (-Wc++11-extensions) [impl.clang] */
            if (at(PreprocessingOpOrPunc::Ellipsis))
                add_token();
            count++;
            if (!accept(PreprocessingOpOrPunc::Comma))
                break;
        }
        if (count > 1)
            finish_node(SyntaxKind::TypeIdList, list_mark, list_first);
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to close the dynamic-exception-specification",
                        "except.spec");
    return finish_node(SyntaxKind::DynamicExceptionSpecification, mark, first);
}

} // namespace cplusplus

} // extern "C++"
