/*
 * pack-indexing.cpp: [ext:clang_pack_indexing] (clang Language Extensions,
 * Pack indexing: C++26's P2662R3, which clang accepts in every mode and
 * libc++'s tuple and integer_sequence use): one element of a pack, from 0.
 *
 *     simple-type-specifier:
 *         clang-pack-index-specifier
 *
 *     clang-pack-index-specifier:
 *         identifier ... [ constant-expression ]
 *
 *     primary-expression:
 *         clang-pack-index-expression
 *
 *     clang-pack-index-expression:
 *         identifier ... [ constant-expression ]
 *
 * The identifier names a pack; the index is a converted constant expression
 * of type std::size_t less than the pack's size.  The element is what the
 * identifier denotes in the pattern of an expansion of the pack
 * ([temp.variadic]/5) analysed for that element.
 */
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

/* identifier ... [ and not an attribute-specifier's [[ ([dcl.attr.grammar]
   /7), which may follow a declarator's ellipsis */
bool Parser::pack_index_follows()
{
    return at_identifier() && at(PreprocessingOpOrPunc::Ellipsis, 1) &&
           at(PreprocessingOpOrPunc::LeftBracket, 2) &&
           !at(PreprocessingOpOrPunc::LeftBracket, 3);
}

NodeIndex Parser::clang_pack_index(SyntaxKind kind)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* identifier */
    add_token(); /* ... */
    add_token(); /* [ */
    FlagSet greater(greater_is_operator, true);
    constant_expression();
    if (failed())
        return nullptr;
    if (!accept(PreprocessingOpOrPunc::RightBracket))
        return expected("']' to end the pack index", "ext.clang");
    return finish_node(kind, mark, first);
}

} // namespace cplusplus
