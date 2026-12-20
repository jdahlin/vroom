/*
 * diagnostics.h: how a rule of sema2 reports (doc/PLAN-sema2.md).
 *
 * Only refusals for now: the first rule that finds a program ill-formed
 * designs the typed diagnostics beside them.
 */
#pragma once

#include "frontend/cplusplus/syntax.h"

namespace cplusplus::sema2
{

class Diagnostics
{
  public:
    Diagnostics(TokenStream &tokens, int errfd) : tokens(tokens), errfd(errfd)
    {
    }
    /* sema2 has no rule yet for `what` (of [subclause]), written at `at` */
    void not_yet(SyntaxRef at, const char *subclause, const char *what);
    uint32_t errors() const
    {
        return error_count;
    }

  private:
    TokenStream &tokens;
    int errfd;
    uint32_t error_count = 0;
};

} // namespace cplusplus::sema2
