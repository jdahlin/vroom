/*
 * driver.h: the compile job's interface: run one job from a clang command line (driver_job_run), compare
 * a token stream against a reference (driver_tokens_compare), and the counters of a -c job's phases.
 *
 * The module (src/driver/, job.c is its entry) turns a clang command line into one job: -E, -S/-c
 * (C or assembler), --cmp, --vcc-tokhash or --explain, and writes the output; it is the only thing
 * vpp and vccd call to compile.  driver_job_run is thread safe and touches no process state: the
 * working directory, the environment and the file descriptors come in through driver_environment, so under vccd
 * they are the client's.  It returns the exit status (0 ok, 1 failed, 2 usage) and reports on
 * env->errfd.  The thread-local driver_client_umask and driver_client_connection are set by the caller (vccd's dispatcher and
 * worker) before the call.  The phase totals are atomics summed over all jobs of the process; the
 * vperf per-thread ones are for the thread that ran the job.  Depends on the preprocessor and the
 * front end; the modules above it (server/, bin/) include only this header.
 */
#ifndef VCC_PPDRIVER_H
#define VCC_PPDRIVER_H

namespace driver
{

} // namespace driver
namespace pp
{
struct DiagSink;
} // namespace pp
namespace driver
{

} // namespace driver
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
    char **envp; /* the client's environment (vccd); NULL: this process's */
    pp::DiagSink
        *diagnostic_sink; /* vccd: the build's diagnostics store (NULL: none) */
    int error_is_terminal; /* errfd is a capture of a terminal's diagnostics (vccd): colors as for it */
    int infd; /* the input `-` is read from (0: this process's stdin) */
    const char *
        input_text; /* non-NULL: the input `-` already read (vccd keeps it for a fallback) */
    size_t input_length;
    /* with -fcxx-prefix=: called at the stop after the prefix, and may give
       the job other files (vccd's prefix worker and vbuild --prefix-server
       fork there).  Only for jobs without -g. */
    void (*cxx_boundary)(void *context, driver::Files *files);
    void *cxx_boundary_context;
    /* every path the C++ preprocessor asks the filesystem about, found or
       not (as the process is to see it); or NULL */
    void (*cxx_probe)(void *context, const char *path);
    void *cxx_probe_context;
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
bool pch_prefix_open(const char *cwd, int argc, char **argv, PchPrefix *out);
void pch_prefix_close(PchPrefix *p);
/* the memory image beside a recipe (doc/PLAN-pch.md P3): the recipe's
   hash when every input it lists still has its size and mtime, else 0 */
unsigned long long pch_recipe_current(const char *cwd, const char *path);

/* the client's umask for files a job creates (-1: the process's own) */
extern _Thread_local int client_umask;
/* vccd: the client's connection; a job whose client has gone writes no output */
extern _Thread_local int client_connection;

/* one -E job; argv[0] is ignored.  Returns the exit status. */
int job_run(int argc, char **argv, const driver::Environment *env);
/* x86_64-w64-mingw32 without -c/-S/-E: compile the sources (driver_job_run) and link them with the
 * MinGW-w64 CRT and libvccrt.a (driver/link-mingw.cpp); LINK runs the linker on the vlink argv it is given */
using LinkerFunction = int(int argc, char **argv, void *ctx);
bool mingw_link_wanted(int argc, char **argv);
int mingw_link_run(int argc, char **argv, const driver::Environment *env,
                   driver::LinkerFunction *link, void *ctx);
/* token-by-token comparison of ours[0..on) with the file refpath (0: same) */
int tokens_compare(const char *ours, size_t on, const char *refpath);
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
extern _Thread_local port::Perf phase_counters[driver::DriverPhaseCount];
static inline void phase_add(int ph, port::Perf t0)
{
    port::Perf d = port::performance_subtract(port::performance_now(), t0);

    driver::phase_counters[ph].ins += d.ins;
    driver::phase_counters[ph].cyc += d.cyc;
}

} // namespace driver
#endif
