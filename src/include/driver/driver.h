/*
 * driver.h: the compile job's interface: run one job from a clang command line (driver_job_run), compare
 * a token stream against a reference (driver_tokens_compare), and the counters of a -c job's phases.
 *
 * The module (src/driver/, job.c is its entry) turns a clang command line into one job: -E, -S/-c
 * (C or assembler), --cmp, --vcc-tokhash or --explain, and writes the output; it is the only thing
 * v++ calls to compile.  driver_job_run is thread safe and touches no process state: the
 * working directory, the environment and the file descriptors come in through driver_environment.  It returns the exit status (0 ok, 1 failed, 2 usage) and reports on
 * env->errfd.  The phase totals are atomics summed over all jobs of the process; the
 * vperf per-thread ones are for the thread that ran the job.  Depends on the preprocessor and the
 * front end; the modules above it (server/, bin/) include only this header.
 */
#ifndef VCC_PPDRIVER_H
#define VCC_PPDRIVER_H

struct CplusplusPrefix;
#include <stdbool.h>
#include <array>
namespace driver
{
/* the files of a -c job; depfile NULL: no -MD */
struct Files {
    const char *main_file, *output_file, *depfile, *depfile_target;
    /* a precompiled header's job: the unit's whole command line (pch.cpp,
       pch_delta): its include path, warnings and macros take the place of the
       prefix's at the boundary */
    int delta_argc;
    char **delta_argv;
};
struct Environment {
    const char
        *cwd; /* relative paths are relative to this (NULL: process cwd) */
    int outfd, errfd; /* output without -o; diagnostics */
    char **envp;      /* the client's environment; NULL: this process's */
    int infd;         /* the input `-` is read from (0: this process's stdin) */
    /* with -fcxx-prefix=: called at the stop after the prefix, and may give
       the job other files (vbuild --prefix-server forks there).  Only for jobs without -g. */
    void (*cxx_boundary)(void *context, driver::Files *files);
    void *cxx_boundary_context;
    /* every path the C++ preprocessor asks the filesystem about, found or
       not (as the process is to see it); or NULL */
    void (*cxx_probe)(void *context, const char *path);
    void *cxx_probe_context;
    /* write an output file where it is, not to a temporary renamed over it (a test harness that owns the
       directory: the create, stat and rename were a tenth of a small compile on macOS) */
    bool direct_output;
    /* HU3: in-process immutable prefix (zero fork(), cross-platform). */
    const CplusplusPrefix *cxx_prefix;
    CplusplusPrefix **cxx_prefix_out;
};

/* a C++ unit with -include-pch RECIPE as the prefix path runs it (pch.cpp,
   doc/PLAN-pch.md P2): the command line the prefix is analysed with (the
   recipe's options and includes, the unit's other options, -fcxx-prefix= the
   recipe's header) and the recipe's hash.  false: not eligible (not a vcc
   recipe, C, an -include the recipe does not have, ...) */
struct PchPrefix {
    char **argv;
    int argc;
    std::array<char, 24> hash;
    char *text; /* (the recipe's, which argv points into) */
};
bool pch_prefix_open(const char *cwd, int argc, char **wrapped, PchPrefix *out);
void pch_prefix_close(PchPrefix *p);

/* the compile a command line asks for, one job for each input; argv[0] is ignored.  Returns the exit status. */
int job_run(int argc, char **argv, const driver::Environment *env);
/* x86_64-w64-mingw32 without -c/-S/-E: compile the sources (driver_job_run) and link them with the
 * MinGW-w64 CRT and libvccrt.a (driver/link-mingw.cpp); LINK runs the linker on the vlink argv it is given */
using LinkerFunction = int(int argc, char **argv, void *ctx);
bool mingw_link_wanted(int argc, char **argv);
/* a program is asked for (no -c, -S, -E, ...), and the target named, null for
 * the host (driver/link-request.cpp) */
bool link_requested(int argc, char **argv, const char **triple);
/* the compile options whose value is the next argument, and the arguments that are sources: what the
 * links tell from the link's own (driver/link-request.cpp) */
bool link_option_takes_value(const char *a);
/* ... or an option that vcc ignores does */
bool option_takes_value(const char *a);
bool link_is_source(const char *a);
/* x86_64 Linux without -c/-S/-E: compile the sources and link them with vlink on clang's GNU toolchain
 * line (driver/link-linux.cpp); LINK runs the linker as for mingw_link_run */
bool linux_link_wanted(int argc, char **argv);
int linux_link_run(int argc, char **argv, const driver::Environment *env,
                   driver::LinkerFunction *link, void *ctx);
int mingw_link_run(int argc, char **argv, const driver::Environment *env,
                   driver::LinkerFunction *link, void *ctx);
/* token-by-token comparison of ours[0..on) with the file refpath (0: same) */
int tokens_compare(const char *ours, size_t on, const char *refpath,
                   bool use_cache = true);
/* -c phase totals (ns): cc_run (pp + parse + codegen; driver_emit_nanoseconds: codegen
 * + assembler alone), finishing and writing objects; object bytes */
extern std::atomic<unsigned long long> compile_nanoseconds, emit_nanoseconds,
    object_nanoseconds, object_bytes;
/* -c totals: tokens the parser took from pp_token_next, tokens skipped (decl cache) */
extern std::atomic<unsigned long long> tokens_taken, tokens_skipped;

/* per-thread instruction/cycle totals by phase (vperf.h), summed over the
 * jobs this thread ran: cc_run (pp + parse + sema + codegen), codegen_unit_emit alone
 * (codegen + assembler, calling thread only), object layout + write */
} // namespace driver
#include "port/performance-counters.h"
namespace driver
{
enum {
    DriverPhaseCompile,
    DriverPhaseEmit,
    DriverPhaseObject,
    DriverPhaseCount
};
extern thread_local port::Perf phase_counters[driver::DriverPhaseCount];
static inline void phase_add(int ph, port::Perf t0)
{
    port::Perf d = port::performance_subtract(port::performance_now(), t0);

    driver::phase_counters[ph].ins += d.ins;
    driver::phase_counters[ph].cyc += d.cyc;
}

} // namespace driver
#endif
