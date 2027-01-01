/*
 * Named runs (SEP-3 S2): a run is a list of steps, each one suite with its arguments, registered in C++ beside the
 * suites.  `vtest --run NAME` resolves the steps before anything starts, then starts one `vtest suite` process per
 * step, so that a setting of the whole process (--set regions.check=1) is one step's alone.
 */
#ifndef VTEST_NAMED_RUN_H
#define VTEST_NAMED_RUN_H

#include <array>
#include <cstddef>

namespace vtest_suite
{

struct RunStep {
    const char *name =
        nullptr; /* the step's name in the archive directory and in messages */
    const char *suite = nullptr; /* a registered suite (suite.h) */
    std::array<const char *, 6> arguments =
        {}; /* after the suite name, null-terminated */
};

struct NamedRun {
    const char *name = nullptr;
    const char *about = nullptr;
    const RunStep *steps = nullptr;
    size_t step_count = 0;
    bool probe =
        false; /* a child of a test: left out of --list-runs without --all */
    NamedRun *next = nullptr;
};

/* a run is `static NamedRun r = {...}; static NamedRunRegistration reg(&r);` */
struct NamedRunRegistration {
    explicit NamedRunRegistration(NamedRun *run);
};
NamedRun *named_run_first();

/* vtest --run NAME [-j N] [--record DIR] [--explain] [-O L], vtest --list-runs [--all] */
int named_run_main(int argc, char **argv);

} // namespace vtest_suite

#endif
