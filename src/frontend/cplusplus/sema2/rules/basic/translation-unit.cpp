/*
 * translation-unit.cpp: [basic.link] Program and linkage.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 */
#include "../../sema2.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

uint32_t analyse_translation_unit(const SyntaxTree &tree, TokenStream &tokens,
                                  const Parser &parser, int errfd)
{
    SyntaxContext syntax_context(tree, tokens, parser);
    SyntaxScope views(syntax_context);
    Context context(tokens, errfd);

    syntax::TranslationUnit unit(SyntaxRef(tree.root));
    /* [module.unit]/1: a module unit is one with a module-declaration */
    if (unit.module_declaration()) {
        context.not_yet(unit, "module.unit", "a module unit");
        return context.errors();
    }
    /* [basic.link]/1: "A translation unit consists of a sequence of
       declarations." */
    DeclarationRules declarations(context);
    for (syntax::Declaration d : unit.declaration_seq().declarations())
        declarations.declaration(d);
    return context.errors();
}

} // namespace cplusplus::sema2
