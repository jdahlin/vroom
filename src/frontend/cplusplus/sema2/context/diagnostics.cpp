/*
 * diagnostics.cpp: the errors analysis reports, as clang prints one.
 */
#include "diagnostics.h"

#include <stdio.h>

namespace cplusplus::sema2
{

Failed Diagnostics::not_yet(SyntaxRef at, const char *subclause,
                            const char *what)
{
    return not_yet(location(at), subclause, what);
}

Failed Diagnostics::not_yet(SyntaxElement at, const char *subclause,
                            const char *what)
{
    return not_yet(location(at), subclause, what);
}

Failed Diagnostics::not_yet(Location at, const char *subclause,
                            const char *what)
{
    SourcePosition p = position(at);
    dprintf(errfd, "%s:%u:%u: error: -fsema2 does not analyse %s yet [%s]\n",
            p.file_name, p.line, p.column, what, subclause);
    error_count++;
    return {Failure::Unsupported};
}

Failed Diagnostics::ill_formed(SyntaxElement at, const char *rule,
                               const char *message)
{
    return ill_formed(location(at), rule, message);
}

Failed Diagnostics::ill_formed(Location at, const char *rule,
                               const char *message)
{
    SourcePosition p = position(at);
    dprintf(errfd, "%s:%u:%u: error: %s [%s]\n", p.file_name, p.line, p.column,
            message, rule);
    error_count++;
    return {Failure::Diagnosed};
}

} // namespace cplusplus::sema2
