/*
 * translation-unit.cpp: [basic.link] Program and linkage: the translation unit.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 *
 * [basic.link]/1: "A translation unit consists of a sequence of
 * declarations."
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{

void Parser::prefix_declarations(OwnedArray<NodeIndex> *out)
{
    unit_begun = true;
    unit_mark = begin_node();
    unit_first = position;
    while (!at_end())
        declaration();
    for (size_t i = unit_mark; i < pending.size(); i++)
        if (!pending[i].is_token())
            out->append(pending[i].node());
}

NodeIndex Parser::translation_unit()
{
    if (unit_begun) {
        while (!at_end())
            declaration();
        if (position != unit_first)
            finish_node(SyntaxKind::declaration_seq, unit_mark, unit_first);
        tree.root =
            finish_node(SyntaxKind::translation_unit, unit_mark, unit_first);
        pending.resize(unit_mark);
        return tree.root;
    }
    size_t mark = begin_node();
    TokenIndex first = position;
    /* the second alternative: a module unit ([module.unit]), from C++20 */
    if (tokens.files.behavior.has(LanguageFeature::modules) &&
        (at_module_declaration() ||
         (at_phase4_keyword(PreprocessingTokenKind::ModuleKeyword) &&
          at(PreprocessingOpOrPunc::SEMICOLON, 1))))
        module_unit_rest(!at_module_declaration());
    else
        declaration_seq(false);
    tree.root = finish_node(SyntaxKind::translation_unit, mark, first);
    pending.resize(mark);
    return tree.root;
}

} // namespace cplusplus
