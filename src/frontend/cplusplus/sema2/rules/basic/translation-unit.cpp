/*
 * translation-unit.cpp: [basic.link] Program and linkage.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt
 *             private-module-fragment_opt
 */
#include "../../sema2.h"
#include "../declaration/declaration.h"

namespace cplusplus::sema2
{

uint32_t analyse_translation_unit(const SyntaxTree &tree, TokenStream &tokens,
                                  const Parser &parser, int errfd)
{
    SyntaxContext syntax(tree, tokens, parser);
    SyntaxScope views(syntax);
    Diagnostics diagnostics(tokens, errfd);
    TranslationUnit unit(SyntaxRef(tree.root));
    /* [module.unit]/1: a module unit is one with a module-declaration */
    if (unit.module_declaration()) {
        diagnostics.not_yet(unit, "module.unit", "a module unit");
        return diagnostics.errors();
    }
    /* [basic.link]/1: "A program consists of one or more translation units
       linked together.  A translation unit consists of a sequence of
       declarations." */
    if (DeclarationSeq declarations = unit.declaration_seq())
        for (Declaration d : declarations.declarations())
            analyse_declaration(diagnostics, d);
    return diagnostics.errors();
}

} // namespace cplusplus::sema2
