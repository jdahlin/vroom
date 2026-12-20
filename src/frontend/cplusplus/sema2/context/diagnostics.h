/*
 * diagnostics.h: the errors analysis reports, as clang prints one
 * (doc/PLAN-sema2.md, "Context"): an ill-formed program, or what sema2
 * refuses; each makes the Failed a rule returns (analysed.h).
 */
#pragma once

#include <stdint.h>

#include "../model/type.h"
#include "analysed.h"
#include "diagnostic-text.h"
#include "source.h"

namespace cplusplus::sema2
{

/* (a SourceReader: a diagnostic is at a place in the source) */
class Diagnostics : public SourceReader
{
  public:
    Diagnostics(TokenStream &tokens, int errfd)
        : SourceReader(tokens), errfd(errfd)
    {
    }
    /* sema2 has no rule yet for `what`, of [subclause] */
    Failed not_yet(SyntaxRef at, const char *subclause, const char *what);
    Failed not_yet(SyntaxElement at, const char *subclause, const char *what);
    Failed not_yet(Location at, const char *subclause, const char *what);
    /* the program violates [rule]: `message` */
    Failed ill_formed(SyntaxElement at, const char *rule, const char *message);
    Failed ill_formed(Location at, const char *rule, const char *message);
    /* a warning of clang's group -W`group` at `at`: `message` (no
       failure: analysis goes on) */
    void warning(Location at, const char *group, const char *message);
    /* a note to the diagnostic before it, at `at` */
    void note(Location at, const char *message);
    /* [impl.clang] the type as clang prints it in a diagnostic: `int *`,
       `const int *const`, `int[3]`, `int (*)(int)` */
    void append_type(DiagnosticText &out, Type type) const;
    /* how many errors were reported */
    uint32_t errors() const
    {
        return error_count;
    }

  private:
    int errfd;
    uint32_t error_count = 0;
};

} // namespace cplusplus::sema2
