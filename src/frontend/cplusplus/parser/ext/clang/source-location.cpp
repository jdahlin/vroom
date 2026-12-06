/*
 * source-location.cpp: [ext:clang_source_location] (clang Language
 * Extensions, Source location builtins): __builtin_source_location(), the
 * primitive of libc++'s std::source_location::current
 * ([support.srcloc.cons]/1), and __builtin_FILE(), __builtin_FILE_NAME(),
 * __builtin_FUNCTION(), __builtin_LINE() and __builtin_COLUMN(), the
 * values it is made of.
 *
 *     primary-expression:
 *         clang-source-location-expression
 *
 *     clang-source-location-expression:
 *         __builtin_source_location ( )
 *         __builtin_FILE ( )
 *         __builtin_FILE_NAME ( )
 *         __builtin_FUNCTION ( )
 *         __builtin_LINE ( )
 *         __builtin_COLUMN ( )
 *
 * The values are those of the place the builtin is written at, except in
 * a default argument ([dcl.fct.default]/5, "evaluated each time the
 * function is called"), where they are those of the call that uses it (as
 * std::source_location::current's default argument is written), and in a
 * default member initializer, where they are those of the constructor that
 * uses it (not of an aggregate initialization's: declaration/initializer.cpp
 * analyses those, and gives them their own).  __builtin_LINE and
 * __builtin_COLUMN are unsigned int; the others const char*.
 */
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

node_index Parser::clang_source_location_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* __builtin_source_location, __builtin_FILE, ... */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
        !accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("'()' after the builtin's name", "ext.clang");
    return finish_node(syntax_kind::clang_source_location_expression, mark,
                       first);
}

} // namespace cplusplus
