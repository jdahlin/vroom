/*
 * sema2.cpp: sema2's entry point (sema2.h): a translation unit analysed
 * by the rules (rules/) a declaration at a time as the parser finishes
 * each, then, when well-formed, lowered (lower/).  The
 * only file that names both.
 */
#include "sema2.h"
#include <stdio.h>
#include "lower/back-end.h"
#include "lower/lowering.h"
#include "rules/declaration/declarations.h"

namespace cplusplus::sema2
{

struct Analysis::State {
    State(const SyntaxTree &tree, TokenStream &tokens, const Parser &parser,
          int errfd, bool statistics)
        : tree(tree), tokens(tokens), parser(parser), errfd(errfd),
          statistics(statistics), context(tokens, errfd), declarations(context),
          analysis(statistics)
    {
    }
    /* the views read the tree's arrays, which move as the parser adds to
       them: a context is made for each call, never kept */
    SyntaxContext syntax() const
    {
        return {tree, tokens, parser};
    }
    const SyntaxTree &tree;
    TokenStream &tokens;
    const Parser &parser;
    int errfd;
    bool statistics;
    Context context;
    DeclarationRules declarations;
    Measurement analysis;
};

Analysis::Analysis(const SyntaxTree &tree, TokenStream &tokens,
                   const Parser &parser, int errfd, bool statistics)
    : state(tree, tokens, parser, errfd, statistics)
{
}

Analysis::~Analysis() = default;

void Analysis::declaration(NodeIndex declaration)
{
    State &s = *state;
    SyntaxContext syntax = s.syntax();
    SyntaxScope views(syntax);
    s.analysis.start();
    /* as the declaration-seq's range gives it: a declaration the parser
       kept as tokens is one too */
    s.declarations.declaration(syntax::Declaration(declaration));
    s.analysis.stop();
}

uint32_t Analysis::finish(Optional<cc::Context &> unit)
{
    State &s = *state;
    SyntaxContext syntax = s.syntax();
    SyntaxScope views(syntax);
    s.analysis.start();
    s.declarations.translation_unit(
        syntax::TranslationUnit(SyntaxRef(s.tree.root)));
    s.analysis.stop();
    if (s.statistics)
        s.context.print_statistics(s.errfd, s.analysis);
    if (s.context.errors() || !unit)
        return s.context.errors();
    BackEnd back_end(*unit);
    Lowering lowering(s.context, back_end, s.statistics);
    lowering.translation_unit();
    if (s.statistics)
        dprintf(s.errfd, "sema2-statistics: constant-visits\t%llu\n",
                static_cast<unsigned long long>(lowering.constant_visits()));
    return s.context.errors();
}

} // namespace cplusplus::sema2
