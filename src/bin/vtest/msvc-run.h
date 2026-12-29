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
#include "port/process.h"

namespace vtest_suite
{

struct MsvcSelection {
    char *sources = nullptr;  /* a line "NAME RELATIVE-PATH FLAGS..." each */
    char *expected = nullptr; /* a line "NAME EXIT-STATUS" each */
    int count = 0;
};

/* about COUNT of the programs the cxx-run suite runs for the target of CPU (x86_64, aarch64) */
MsvcSelection msvc_run_select(const char *root, int count, const char *cpu);

/* RESULTS: the Windows job's result lines (PASS, FAIL, LINK, COMPILE, CRASH, EMPTY ...).  The
   report (the failures and a summary) goes to *report, malloc'ed; the result is the exit status */
int msvc_run_judge(const char *results, char **report);

/* NAME's result line: how its process ended against the exit status it must have.  An .expect
   file has POSIX's, the low byte */
char *msvc_run_verdict(const char *name, const port::ChildExit &how, int want);

/* vtest --msvc-run emit TGZ [-n N] | emit-arm64 TGZ [-n N] | run DIRECTORY LINKER RUNTIME [-j N] |
   judge RESULTS.  emit-arm64's archive
   has the programs' objects too, compiled for aarch64-pc-windows-msvc by the v++ beside vtest (the
   arm64 runner has no compiler of ours), and in compile.txt a COMPILE line for each refused.
   run, on that runner: the archive unpacked in DIRECTORY, every object linked by LINKER
   (link.exe, its libraries on LIB) with RUNTIME (vccrt-arm64.lib), run and judged */
int msvc_run_main(int argc, char **argv);

} // namespace vtest_suite
#endif
