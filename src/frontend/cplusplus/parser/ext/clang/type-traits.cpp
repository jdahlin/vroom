/*
 * type-traits.cpp: [ext:clang_type_traits] (clang Language Extensions,
 * Type Trait Primitives): the compiler's answers to <type_traits>'
 * questions, which libstdc++ and libc++ use when __has_builtin says they
 * exist.
 *
 *     primary-expression:
 *         clang-type-trait-expression
 *
 *     clang-type-trait-expression:
 *         clang-type-trait ( clang-type-trait-argument-list )
 *
 *     clang-type-trait-argument-list:
 *         clang-type-trait-argument
 *         clang-type-trait-argument-list , clang-type-trait-argument
 *
 *     clang-type-trait-argument:
 *         type-id ..._opt
 *         assignment-expression ..._opt
 *
 *     simple-type-specifier:
 *         clang-type-transformation
 *
 *     clang-type-transformation:
 *         clang-type-transformation-keyword ( type-id )
 *
 * The keywords are extension-keywords.h's TypeTrait and
 * TypeTransformation rows.  Most traits take type-ids; __array_extent's
 * second argument is an expression: an argument is a type-id when the
 * tokens can be one ([dcl.ambig.res]/2's rule).  __is_lvalue_expr and
 * __is_rvalue_expr take one expression, never a type-id.  How many arguments each takes is not
 * grammar.  With clang_type_trait_names the keyword is an identifier when
 * no '(' follows (parse/token-stream.cpp).
 */
module;

#include <stddef.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::clang_type_trait_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* the trait */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after the type trait", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    /* __is_lvalue_expr and __is_rvalue_expr take one expression, which
       may have commas, and never a type-id (clang parses
       __is_rvalue_expr(int(C())) as a cast) */
    OwnedBuffer written;
    tokens.spelling(first, written.get());
    /* [temp.res]/5: the arguments are types, but a dimension's number and
       what __builtin_vectorelements asks of */
    std::string_view name(written.data(), written.size());
    bool takes_types =
        name != "__array_extent" && name != "__builtin_vectorelements";
    if (written.size() == 16 &&
        (!memcmp(written.data(), "__is_lvalue_expr", 16) ||
         !memcmp(written.data(), "__is_rvalue_expr", 16))) {
        expression();
        if (failed())
            return {};
    } else if (!at(PreprocessingOpOrPunc::RightParenthesis)) {
        for (;;) {
            bool type = false;
            {
                TentativeParse attempt(*this);
                FlagSet only(type_id_only, takes_types);
                type_id();
                if (!failed() && (at(PreprocessingOpOrPunc::Comma) ||
                                  at(PreprocessingOpOrPunc::RightParenthesis) ||
                                  at(PreprocessingOpOrPunc::Ellipsis))) {
                    attempt.commit();
                    type = true;
                }
            }
            if (!type) {
                assignment_expression();
                if (failed())
                    return 0;
            }
            accept(PreprocessingOpOrPunc::Ellipsis);
            if (!accept(PreprocessingOpOrPunc::Comma))
                break;
        }
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the type trait's arguments", "ext.clang");
    return finish_node(SyntaxKind::ClangTypeTraitExpression, mark, first);
}

NodeIndex Parser::clang_type_transformation()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* the transformation */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after the type transformation", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    FlagSet only(type_id_only, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the type transformation", "ext.clang");
    return finish_node(SyntaxKind::ClangTypeTransformation, mark, first);
}

} // namespace cplusplus

} // extern "C++"
