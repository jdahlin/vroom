/*
 * sema2.h: the C++ semantic rules rewritten (doc/PLAN-sema2.md), chosen by
 * -fsema2.  sema2 uses nothing of the old analysis (sema/, sema.h): it reads
 * the parser's syntax tree through the grammar views and answers with its
 * own model.  What it has no rule for yet it refuses, naming the subclause.
 */
#pragma once

#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/syntax.h"

namespace cc
{
struct Context;
} // namespace cc

namespace cplusplus::sema2
{

/* [basic.link]/1: analyse the translation unit whose syntax is the tree's
   root; diagnostics go to errfd.  With a back end's unit, a well-formed
   translation unit is lowered into it (lower/).  With statistics, the
   model's sizes and records made follow (-fcxx-sema2-statistics).  The number
   of errors */
uint32_t analyse_translation_unit(const SyntaxTree &tree, TokenStream &tokens,
                                  const Parser &parser, int errfd,
                                  Optional<cc::Context &> unit,
                                  bool statistics);

} // namespace cplusplus::sema2
