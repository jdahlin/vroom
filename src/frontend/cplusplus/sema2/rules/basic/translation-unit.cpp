/*
 * translation-unit.cpp: [basic.link] Program and linkage.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 */
#include "../../sema2.h"
#include "../declaration/declarations.h"
#include "../../lower/back-end.h"
#include "../../lower/lowering.h"

namespace cplusplus::sema2
{

uint32_t analyse_translation_unit(const SyntaxTree &tree, TokenStream &tokens,
                                  const Parser &parser, int errfd,
                                  Optional<cc::Context &> unit, bool statistics)
{
    SyntaxContext syntax_context(tree, tokens, parser);
    SyntaxScope views(syntax_context);
    Context context(tokens, errfd);

    syntax::TranslationUnit translation_unit(SyntaxRef(tree.root));
    /* [module.unit]/1: a module unit is one with a module-declaration */
    if (translation_unit.module_declaration()) {
        context.not_yet(translation_unit, "module.unit", "a module unit");
        return context.errors();
    }
    /* [basic.link]/1: "A translation unit consists of a sequence of
       declarations." */
    DeclarationRules declarations(context);
    Measurement analysis(statistics);
    for (syntax::Declaration d :
         translation_unit.declaration_seq().declarations())
        declarations.declaration(d);
    analysis.stop();
    if (statistics)
        context.print_statistics(errfd, analysis);
    if (context.errors() || !unit)
        return context.errors();
    BackEnd back_end(*unit);
    Lowering lowering(context, back_end);
    lowering.translation_unit();
    return context.errors();
}

} // namespace cplusplus::sema2
