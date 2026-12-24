#ifndef VCC_BIN_VIRTEST_VIRTEST_H
#define VCC_BIN_VIRTEST_VIRTEST_H

/* virtest's command line, as a function: the arguments after argv[0], the unit printed on standard output, the exit status */
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace virtest
{
int run(int argc, char **argv);
/* the same with its standard output and error on streams of the caller's (one call per thread at a time) */
/* the same on a unit's text in memory: every FILE argument reads it */
int run_text(int argc, char **argv, const char *text, size_t size,
             FILE *out_stream, FILE *err_stream);
int run_to(int argc, char **argv, FILE *out_stream, FILE *err_stream);

/* what --equiv-dump found of one row of the compiler's pass table */
struct PassResult {
    std::array<char, 48> name;
    uint32_t functions; /* it ran on */
    uint32_t changed;   /* ... and changed */
    uint32_t equal;     /* changed, and the runs before and after are equal */
    uint32_t failed;    /* they differ, or what it left is no valid VIR */
};
struct PassResults {
    /* (a row per name of the pass table; one too many is a VBUG, not a row left out) */
    std::array<PassResult, 128> pass;
    uint32_t count;
};
/* text, NUL after it: the output of v++ -fvir-dump-after=all; adds to results, the failures on out_stream */
void equiv_dump(const char *text, size_t size, uint32_t seeds,
                PassResults *results, FILE *out_stream);
} // namespace virtest

#endif
