/*
 * sema2.h: the C++ semantic rules (doc/PLAN-sema2.md).  They read the
 * parser's syntax tree through the grammar views and answer with their own
 * model.  What it has no rule for yet it refuses, naming the subclause.
 */
#pragma once

#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/syntax.h"
#include "diagnostic-sink.h"

namespace cc
{
struct Context;
} // namespace cc

namespace cplusplus::sema2
{

/* [basic.link]/1: a translation unit's analysis, made once the parse is
   complete; diagnostics go to the sink.  With statistics, the model's sizes
   and records made follow on errfd (-fcxx-analysis-statistics).  The parser runs on its
   own lookup (DeclaredNames) and sema2 stays idle while it parses: the
   analysis is one traversal of the tree (doc/PLAN-sema2.md, "With the
   parser") */
class Analysis
{
  public:
    Analysis(const SyntaxTree &tree, TokenStream &tokens, const Parser &parser,
             DiagnosticConsumer &diagnostics, DiagnosticSink &sink, int errfd,
             bool statistics);
    ~Analysis();
    Analysis(const Analysis &) = delete;
    Analysis &operator=(const Analysis &) = delete;
    /* the translation unit's declarations in order, then, with a back
       end's unit and no error, lowering into it (lower/).  The number of
       errors */
    uint32_t finish(Optional<cc::Context &> unit, const char *main_path);
    /* ... of which these are of code there is no rule for yet */
    uint32_t refusals() const;

    /* after finish, with errors or not: the claims -fcxx-dump asks for
       (context/claims.cpp), each part's after a line `#cxx-dump NAME` */
    struct Claims {
        bool declarations = false;
        bool lookups = false;
        bool layouts = false;
    };
    void write_claims(Claims wanted, common::Buffer *out);

  private:
    struct State;
    OwnedObject<State> state;
};

} // namespace cplusplus::sema2
