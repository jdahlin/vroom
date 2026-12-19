#ifndef VCC_BIN_VTEST_MSVC_RUN_H
#define VCC_BIN_VTEST_MSVC_RUN_H
/*
 * The Linux half and the verdict of the MSVC target's cxx/run job (.github/workflows/msvc.yml,
 * doc/PLAN-msvc.md): which programs the Windows runner builds, with the exit status each must
 * have, and the judging of the result lines it writes.  Every program must pass: there is no list
 * of known failures.  A program whose values are the Microsoft ABI's has a twin in run-msvc, one
 * the target has no form of says `cxx-run-requires: os!=windows`.
 */
#include "suite.h"

namespace vtest_suite
{

struct MsvcSelection {
    char *sources = nullptr;  /* a line "NAME RELATIVE-PATH FLAGS..." each */
    char *expected = nullptr; /* a line "NAME EXIT-STATUS" each */
    int count = 0;
};

/* about COUNT of the programs the cxx-run suite runs for the target */
MsvcSelection msvc_run_select(const char *root, int count);

/* RESULTS: the Windows job's result lines (PASS, FAIL, LINK, COMPILE, CRASH, EMPTY ...).  The
   report (the failures and a summary) goes to *report, malloc'ed; the result is the exit status */
int msvc_run_judge(const char *results, char **report);

/* vtest --msvc-run emit TGZ [-n N] | judge RESULTS */
int msvc_run_main(int argc, char **argv);

} // namespace vtest_suite
#endif
