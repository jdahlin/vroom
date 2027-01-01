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
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

void Parser::prefix_declarations(OwnedArray<NodeIndex> *out)
{
    unit_begun = true;
    unit_mark = begin_node();
    unit_first = position;
    declarations_to_end();
    for (size_t i = unit_mark; i < pending.size(); i++)
        if (!pending[i].is_token())
            out->append(pending[i].node());
}

void Parser::units_ahead(OwnedArray<NodeIndex> *out)
{
    size_t mark = begin_node();
    if (at_module_declaration())
        recover_declaration(&Parser::module_declaration);
    while (!at_end())
        declaration();
    for (size_t i = mark; i < pending.size(); i++)
        if (!pending[i].is_token())
            out->append(pending[i].node());
    pending.resize(mark);
}

NodeIndex Parser::translation_unit()
{
    /* (after leading declarations; with none, the unit may be a module's) */
    if (unit_begun && position != unit_first) {
        declarations_to_end();
        if (position != unit_first)
            finish_node(SyntaxKind::DeclarationSeq, unit_mark, unit_first);
        tree.root =
            finish_node(SyntaxKind::TranslationUnit, unit_mark, unit_first);
        pending.resize(unit_mark);
        return tree.root;
    }
    size_t mark = begin_node();
    TokenIndex first = position;
    translation_unit_declarations();
    tree.root = finish_node(SyntaxKind::TranslationUnit, mark, first);
    pending.resize(mark);
    return tree.root;
}

void Parser::translation_unit_declarations()
{
    /* the second alternative: a module unit ([module.unit]), from C++20 */
    bool has_modules = tokens.files.behavior.has(LanguageFeature::Modules);
    if (has_modules && (at_module_declaration() || at_global_module_fragment()))
        module_unit();
    else if (has_modules && !at_end() &&
             tokens.files.is_precompiled(tokens.location(position)))
        precompiled_unit_declarations();
    else
        declaration_seq(false);
}

} // namespace cplusplus

} // extern "C++"
