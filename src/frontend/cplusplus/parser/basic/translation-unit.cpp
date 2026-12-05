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

void parser::prefix_declarations(owned_array<node_index> *out)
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

node_index parser::translation_unit()
{
    if (unit_begun) {
        while (!at_end())
            declaration();
        if (position != unit_first)
            finish_node(syntax_kind::declaration_seq, unit_mark, unit_first);
        tree.root =
            finish_node(syntax_kind::translation_unit, unit_mark, unit_first);
        pending.resize(unit_mark);
        return tree.root;
    }
    size_t mark = begin_node();
    token_index first = position;
    /* the second alternative: a module unit ([module.unit]), from C++20 */
    if (tokens.files.behavior.has(language_feature::modules) &&
        (at_module_declaration() ||
         (at_phase4_keyword(preprocessing_token_kind::module_keyword) &&
          at(preprocessing_op_or_punc::SEMICOLON, 1))))
        module_unit_rest(!at_module_declaration());
    else
        declaration_seq(false);
    tree.root = finish_node(syntax_kind::translation_unit, mark, first);
    pending.resize(mark);
    return tree.root;
}

} // namespace cplusplus
