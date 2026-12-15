#ifndef VCC_BIN_VIRTEST_VIRTEST_H
#define VCC_BIN_VIRTEST_VIRTEST_H

/* virtest's command line, as a function: the arguments after argv[0], the unit printed on standard output, the exit status */
#include <stddef.h>
#include <stdio.h>

namespace virtest
{
int run(int argc, char **argv);
/* the same with its standard output and error on streams of the caller's (one call per thread at a time) */
/* the same on a unit's text in memory: every FILE argument reads it */
int run_text(int argc, char **argv, const char *text, size_t size,
             FILE *out_stream, FILE *err_stream);
int run_to(int argc, char **argv, FILE *out_stream, FILE *err_stream);
} // namespace virtest

#endif
