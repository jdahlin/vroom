/*
 * Check suites: a suite whose cases are judged by a function in this process, with no program to build
 * and run (VIR's units, shape tests, generated checks).  A suite sets Suite::run;
 * this file does the rest: the name filter, the pool, a case in a forked child when it can crash or must
 * own the standard streams, and the report.
 */
#ifndef VCC_BIN_VTEST_CHECK_H
#define VCC_BIN_VTEST_CHECK_H

#include <array>
#include "suite.h"

namespace vtest_suite
{

/* A judge returns null when the case passes, else why not (malloc'ed).  A judge that cannot run the case on this host or
   in this configuration returns unsupported("reason") instead: the archive says UNSUPPORTED, not FAIL.
       char *judge(void *, int)
       {
           if (!host_has_avx512())
               return unsupported("needs AVX-512");
           ...
       }
   (An unsupported case still counts in the summary's failures: the usual CI rules, where UNSUPPORTED is not a pass.) */
inline constexpr const char *unsupported_marker = "\x01unsupported\x01";
char *unsupported(const char *why);
/* ERROR: the case could not run (a fixture failed), as opposed to a verdict of its own */
inline constexpr const char *error_marker = "\x01error\x01";
char *error(const char *why);
/* the label a judge's reason asks for (UNSUPPORTED, ERROR, else FAIL), `why` moved past its marker */
const char *marker_label(const char **why);
using JudgeFunction = char *(*)(void *context, int index);

struct CheckCases {
    const char *suite = nullptr;
    common::vector<char *> names;
    common::vector<int>
        timeouts; /* Test::timeout in ms by collected index, 0 inherits */
    common::vector<char *> skipped; /* "name: reason", dropped at collection */
    JudgeFunction judge = nullptr;
    void *context = nullptr;
    bool forked =
        false; /* each case in a child of its own (crash containment, own stdout) */
};

/* run the cases; the exit status of the suite */
int check_run(CheckCases *cases, const Options &o);

/* the standard streams of a (forked) judge, captured: end gives their bytes (malloc'ed, NUL after) */
struct Capture {
    int saved_out = -1, saved_err = -1, out_fd = -1, err_fd = -1;
    std::array<char, 4096> out_path = {},
                           err_path = {}; /* (the scratch files' names) */
};
void capture_begin(Capture *c);
void capture_end(Capture *c, char **out, size_t *out_length, char **err,
                 size_t *err_length);

/* run one driver job (v++'s command line without argv[0]) in this process: status, diagnostics in *err, the output without -o in *out (when given) */
int compile_capture(const char *cwd, char **argv, int argc, char **err,
                    char **out = nullptr, const char *name = "vcc");

/* the text, or "" for a null pointer */
inline const char *text_or_empty(const char *s)
{
    if (s)
        return s;
    return "";
}

/* the text of function NAME in assembly: after its label up to its .size line; null when missing */
char *asm_function_body(const char *assembly, const char *name);

/* every file below dir (relative paths, sorted) whose name ends in one of the suffixes */
/* the cases whose file under DIR contains NEEDLE are dropped (listed as skipped): what they need is not on this host */
void cases_drop_needing(CheckCases *cases, const char *dir, const char *needle);
void files_below(const char *dir, const char *const *suffixes, int suffix_count,
                 common::vector<char *> *out);

} // namespace vtest_suite

#endif
