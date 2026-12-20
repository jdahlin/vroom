/*
 * sema2.h: the C++ semantic rules rewritten (doc/PLAN-sema2.md), chosen by
 * -fsema2.  sema2 uses nothing of the old analysis (sema/, sema.h): it reads
 * the parser's syntax tree through the grammar views and answers with its
 * own model.  What it has no rule for yet it refuses, naming the subclause.
 */
#pragma once

#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/syntax.h"

namespace cc
{
struct Context;
} // namespace cc

namespace cplusplus::sema2
{

/* [basic.link]/1: a translation unit analysed one declaration at a time,
   as the parser finishes each of its declaration-seq's; diagnostics go to
   errfd.  With statistics, the model's sizes and records made follow
   (-fcxx-sema2-statistics) */
class Analysis
{
  public:
    Analysis(const SyntaxTree &tree, TokenStream &tokens, const Parser &parser,
             int errfd, bool statistics);
    ~Analysis();
    Analysis(const Analysis &) = delete;
    Analysis &operator=(const Analysis &) = delete;
    /* [dcl.pre]/1: the declaration the parser has just finished; the tree
       holds everything before it, and nothing after */
    void declaration(NodeIndex declaration);
    /* the parse is complete: the translation unit's own rules, then, with a
       back end's unit and no error, lowering into it (lower/).  The number
       of errors */
    uint32_t finish(Optional<cc::Context &> unit);

  private:
    struct State;
    OwnedObject<State> state;
};

} // namespace cplusplus::sema2
