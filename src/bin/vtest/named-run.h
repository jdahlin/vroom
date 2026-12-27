/*
 * Named runs (SEP-3 S2): a run is a list of steps, each one suite with its arguments and the environment that
 * suite needs, registered in C++ beside the suites.  `vtest --run NAME` resolves the steps before anything starts,
 * then starts one `vtest suite` process per step, so that a step's process settings (a presence switch such as
 * VCC_DR, which the caches read once per process) exist before its workers and never change under them.  Every
 * step starts from the parent's environment with the managed names removed, then the step's own values; a
 * contaminated parent cannot turn a switch on, and VCC_DR=0 is still a presence.
 */
#ifndef VTEST_NAMED_RUN_H
#define VTEST_NAMED_RUN_H

#include <array>
#include <cstddef>

namespace vtest_suite
{

struct EnvSetting {
    const char *name = nullptr;
    const char *value = nullptr;
};

struct RunStep {
    const char *name =
        nullptr; /* the step's name in the archive directory and in messages */
    const char *suite = nullptr; /* a registered suite (suite.h) */
    std::array<const char *, 6> arguments =
        {}; /* after the suite name, null-terminated */
    std::array<EnvSetting, 4> environment = {}; /* null name ends the list */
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

/* the environment variables a step controls: removed from every step's process before its own values go in */
constexpr std::array<const char *, 4> managed_environment = {
    "VCC_DR", "VCC_DR_GAIN", "VCC_VMREG_CHECK", "VCC_SYNTAX_RELEASE_CHECK"};

} // namespace vtest_suite

#endif
