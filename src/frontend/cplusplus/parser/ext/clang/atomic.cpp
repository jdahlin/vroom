/*
 * atomic.cpp: [ext:clang_atomic] (clang Language Extensions, C11 _Atomic
 * in C++): C's atomic type specifier, which libc++'s
 * __atomic/support/c11.h declares std::atomic's object with.
 *
 *     simple-type-specifier:
 *         clang-atomic-type-specifier
 *
 *     clang-atomic-type-specifier:
 *         _Atomic ( type-id )
 *
 *     decl-specifier:
 *         _Atomic
 *
 * (the second C's atomic type qualifier, decl-specifier.cpp: the type the
 * other specifiers name made atomic)
 * The type has C11's atomic layout (unary-expression.cpp, atomic_layout).  An
 * atomic object of an integer, enumeration or pointer type of 1, 2, 4 or 8
 * bytes (atomic_value_type) is read where it is not the operand of &,
 * sizeof or an assignment's left operand (expression, operand_value: C's
 * atomic load), assigned and compound-assigned (assignment_of: C's atomic
 * store and read-modify-write), and the __atomic builtins take a pointer
 * to it, as do the __c11_atomic builtins, which also move a class value
 * (atomic_class_value_type).  Other atomic types, ++ and --, are not
 * analysed yet.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::clang_atomic_type_specifier()
{
    if (!at(PreprocessingOpOrPunc::LeftParenthesis, 1))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* _Atomic */
    add_token(); /* ( */
    FlagSet greater(greater_is_operator, true);
    FlagSet only(type_id_only, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the atomic type specifier", "ext.clang");
    return finish_node(SyntaxKind::ClangAtomicTypeSpecifier, mark, first);
}

} // namespace cplusplus

} // extern "C++"
