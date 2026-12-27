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

#include <stdbool.h>
#include <array>
#include <atomic>
namespace driver
{
struct Environment {
    const char
        *cwd; /* relative paths are relative to this (NULL: process cwd) */
    int outfd, errfd; /* output without -o; diagnostics */
    char **envp;      /* the client's environment; NULL: this process's */
    int infd;         /* the input `-` is read from (0: this process's stdin) */
    /* write an output file where it is, not to a temporary renamed over it (a test harness that owns the
       directory: the create, stat and rename were a tenth of a small compile on macOS) */
    bool direct_output;
};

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
/* arm64 macOS likewise, on ld64's line (driver/link-darwin.cpp) */
bool darwin_link_wanted(int argc, char **argv);
int darwin_link_run(int argc, char **argv, const driver::Environment *env,
                    driver::LinkerFunction *link, void *ctx);
/* wasm32 and wasm64 likewise, on wasm-ld's line (driver/link-wasm.cpp) */
bool wasm_link_wanted(int argc, char **argv);
int wasm_link_run(int argc, char **argv, const driver::Environment *env,
                  driver::LinkerFunction *link, void *ctx);
int mingw_link_run(int argc, char **argv, const driver::Environment *env,
                   driver::LinkerFunction *link, void *ctx);
/* token-by-token comparison of ours[0..on) with the file refpath (0: same) */
int tokens_compare(const char *ours, size_t on, const char *refpath,
                   bool use_cache = true);
/* -c totals: bytes of objects; tokens the parser took from pp_token_next, tokens
 * skipped (decl cache).  The phases' times are in port/phase-times.h */
extern std::atomic<unsigned long long> object_bytes, tokens_taken,
    tokens_skipped;

} // namespace driver
#endif
