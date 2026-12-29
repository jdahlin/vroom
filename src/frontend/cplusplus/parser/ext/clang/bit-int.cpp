/*
 * bit-int.cpp: [ext:clang_bit_int] (clang Language Extensions, _BitInt in
 * C++): C23's bit-precise signed integer type, which libc++'s
 * __math/abs.h overloads abs for.
 *
 *     simple-type-specifier:
 *         clang-bit-int-type-specifier
 *
 *     clang-bit-int-type-specifier:
 *         _BitInt ( constant-expression )
 *
 * The type has clang's layout on AArch64 (bit_int_layout).  Its values
 * (conversions, promotions, arithmetic) are not analysed yet: an
 * expression of the type is unsupported, and so is unsigned _BitInt(N).
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::clang_bit_int_type_specifier()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* _BitInt */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after _BitInt", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    constant_expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the _BitInt type specifier", "ext.clang");
    return finish_node(SyntaxKind::ClangBitIntTypeSpecifier, mark, first);
}

} // namespace cplusplus

} // extern "C++"
