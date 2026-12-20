/*
 * diagnostics.cpp: sema2's diagnostics, as clang prints an error.
 */
#include "diagnostics.h"

#include <stdio.h>

namespace cplusplus::sema2
{

void Diagnostics::not_yet(SyntaxRef at, const char *subclause, const char *what)
{
    SourcePosition p = tokens.position(at.first_token());
    dprintf(errfd, "%s:%u:%u: error: -fsema2 does not analyse %s yet [%s]\n",
            p.file_name, p.line, p.column, what, subclause);
    error_count++;
}

} // namespace cplusplus::sema2
