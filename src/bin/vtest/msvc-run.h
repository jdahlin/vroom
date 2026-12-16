#ifndef VCC_BIN_VTEST_MSVC_RUN_H
#define VCC_BIN_VTEST_MSVC_RUN_H
/*
 * The Linux half and the verdict of the MSVC target's cxx/run job (.github/workflows/msvc.yml,
 * doc/PLAN-msvc.md): which src/test/cxx/run programs the Windows runner builds, and the judging of
 * the result lines it writes against src/scripts/msvc-run-known.txt (was src/scripts/msvc-run-tests.py).
 */
#include "suite.h"

namespace vtest_suite
{

/* the programs selected from ROOT/src/test/cxx/run (about COUNT of them): one "NAME RELATIVE-PATH FLAGS..." line each, malloc'ed text */
char *msvc_run_select(const char *root, int count, int *selected);

/* RESULTS: the Windows job's result lines (PASS, FAIL, LINK, COMPILE, CRASH, EMPTY, SKIP ...) judged against KNOWN's rows
   (NAME TAB KIND TAB RESULT TAB WHY; gap and cioracle rows apply).  The report (summary and the unexpected lines) goes to *report, malloc'ed; the result is the exit status. */
int msvc_run_judge(const char *known_path, const char *results, char **report);

/* vtest msvc-run emit TGZ [-n N] | judge RESULTS [--known FILE] */
int msvc_run_main(int argc, char **argv);

} // namespace vtest_suite
#endif
