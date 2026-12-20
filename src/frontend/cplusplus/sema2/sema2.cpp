/*
 * sema2.cpp: sema2's entry point (sema2.h): a translation unit analysed
 * by the rules (rules/), then, when well-formed, lowered (lower/).  The
 * only file that names both.
 */
#include "sema2.h"
#include <stdio.h>
#include "lower/back-end.h"
#include "lower/lowering.h"
#include "rules/declaration/declarations.h"

namespace cplusplus::sema2
{

uint32_t analyse_translation_unit(const SyntaxTree &tree, TokenStream &tokens,
                                  const Parser &parser, int errfd,
                                  Optional<cc::Context &> unit, bool statistics)
{
    SyntaxContext syntax_context(tree, tokens, parser);
    SyntaxScope views(syntax_context);
    Context context(tokens, errfd);

    DeclarationRules declarations(context);
    Measurement analysis(statistics);
    declarations.translation_unit(
        syntax::TranslationUnit(SyntaxRef(tree.root)));
    analysis.stop();
    if (statistics)
        context.print_statistics(errfd, analysis);
    if (context.errors() || !unit)
        return context.errors();
    BackEnd back_end(*unit);
    Lowering lowering(context, back_end, statistics);
    lowering.translation_unit();
    if (statistics)
        dprintf(errfd, "sema2-statistics: constant-visits\t%llu\n",
                static_cast<unsigned long long>(lowering.constant_visits()));
    return context.errors();
}

} // namespace cplusplus::sema2
