/*
 * declaration-statement.cpp: [stmt.dcl] Declaration statement.
 *
 *     declaration-statement:
 *         block-declaration
 *
 * [stmt.dcl]/1: "A declaration statement introduces one or more new names
 * into a block".  The block-declaration passes through (its alternatives
 * are [dcl.pre]'s, block_or_function_declaration and the others).
 *
 *     block-declaration:
 *         simple-declaration
 *         asm-declaration
 *         namespace-alias-definition
 *         using-declaration
 *         using-enum-declaration
 *         using-directive
 *         static_assert-declaration
 *         alias-declaration
 *         opaque-enum-declaration
 */
module;

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::block_declaration()
{
    if (at(ExtensionKeyword::Extension)) /* [ext.gnu] */
        return gnu_extension_prefixed(&Parser::block_declaration);
    FlagSet block(block_scope, true);
    unsigned after = attribute_specifier_seq_end(0);
    if (after) {
        if (at(StandardKeyword::Using, after) &&
            at(StandardKeyword::Namespace, after + 1))
            return using_directive();
        if (at(StandardKeyword::Asm, after))
            return asm_declaration();
        return block_or_function_declaration();
    }
    if (at(StandardKeyword::Namespace)) {
        if (at_identifier(1) && at(PreprocessingOpOrPunc::Equal, 2))
            return namespace_alias_definition();
        /* [namespace.def]: a namespace-definition is a declaration, not a
           block-declaration */
        return expected("a block-declaration", "stmt.dcl");
    }
    if (at(StandardKeyword::Using) && at(StandardKeyword::Namespace, 1))
        return using_directive();
    NodeIndex n = 0;
    if (shared_declaration_alternative(&n))
        return n;
    if (at(StandardKeyword::Asm))
        return asm_declaration();
    /* [temp.explicit]/3: no explicit-instantiation in a block either
       (C++26's `template for` is an expansion statement) */
    if (at(StandardKeyword::Template) && !at(PreprocessingOpOrPunc::Less, 1) &&
        !at(StandardKeyword::For, 1)) {
        consume();
        return expected("'<' after template", "temp.pre");
    }
    if (at(StandardKeyword::Template) || at(StandardKeyword::Export))
        /* a template-declaration is no block-declaration ([temp.pre]/2:
           "A template-declaration can appear only as a namespace scope or
           class scope declaration"): P7 says so */
        return beyond_this_step();
    return block_or_function_declaration();
}

} // namespace cplusplus

} // extern "C++"
