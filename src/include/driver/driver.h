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
#include "frontend/cplusplus/prefix-fact.h"
#include <array>
#include <atomic>
namespace driver
{
/* the names of a job that a C++ compile's boundary may change
   (Environment::cxx_boundary) */
struct BoundaryFiles {
    const char *main_file;      /* as the command line names it */
    const char *output_file;    /* -o, or null */
    const char *depfile;        /* -MF, or null */
    const char *depfile_target; /* -MT/-MQ, or null */
    /* lines of #define and #undef for the callee to give, or null: how the
       job's command line defines macros otherwise than this one's.  They are
       run before the main file, as its command line's */
    const char *definitions;
    /* the lines the compile began with for the command line's -include-pch
       and -include (not to change): #include lines, the last -include's
       last */
    const char *includes;
    /* the files read so far, as spelled (not to change): what the analysis
       at the boundary is the analysis of */
    const char *const *read;
    size_t read_count;
    /* the paths an #include or __has_include looked at and found no file at,
       which are to stay without one */
    const char *const *absent;
    size_t absent_count;
};

struct LinkTimeJob;

struct Environment {
    const char
        *cwd; /* relative paths are relative to this (NULL: process cwd) */
    int outfd, errfd; /* output without -o; diagnostics */
    char **envp;      /* the client's environment; NULL: this process's */
    int infd;         /* the input `-` is read from (0: this process's stdin) */
    /* write an output file where it is, not to a temporary renamed over it (a test harness that owns the
       directory: the create, stat and rename were a tenth of a small compile on macOS) */
    bool direct_output;
    /* a C++ compile that analyses its unit (not -E) stops once at the
       boundary (doc/PLAN-header-sharing.md, I1): what the predefines and the
       -include files declare is analysed, the main file is not opened.  The
       callee may give the job other names, strings that live until the job
       returns: the main file is read then, and the object, the depfile and
       -g's file name are those of a job started with these names.  It may
       fork: the job goes on in both.  Null: no stop.  A job that has no
       boundary (of another language, or whose output is opened before the
       compile: -S, -fcxx-dump=) fails, and writes nothing */
    void (*cxx_boundary)(void *context, BoundaryFiles *files);
    void *cxx_boundary_context;
    /* with cxx_boundary, or null: lines read behind the -include files, before the
       boundary: the module-declaration and the import-declarations every main
       file has, for the units they import.  The main file is read whole */
    const char *cxx_first_lines;
    /* with cxx_boundary, and not null then: set when the job is not that of the same command
       line without a boundary, and is to be run again without one.  Before
       the callback when that is so whatever the main file (the -include
       files' own template definitions, made before the stop, have an
       error, or their text expanded __DATE__, __TIME__, __TIMESTAMP__ or
       __BASE_FILE__); else at the job's end, which then fails and writes no
       output (the main file declares a function one of those definitions
       would have called). */
    bool *cxx_boundary_missed;
    /* with cxx_boundary, or null: the job's -include files are not the
       command's own, and the unit may not include them all.  What it
       reaches and depends on of them is told (prefix-fact.h), from the
       boundary to the job's end; the files it does not reach are left out
       of its depfile.  Whether the job's result is that of the command is
       the caller's to tell from the facts */
    cplusplus::PrefixWatch *cxx_prefix_watch;
    /* the job compiles this unit, at link time, and gives its object there; else null (driver/link-time.h) */
    driver::LinkTimeJob *link_time;
    /* write the modules each source provides and needs, as P1689 (driver/module-scan.cpp) */
    bool module_scan;
};

/* the compile a command line asks for, one job for each input; argv[0] is ignored.  Returns the exit status. */
int job_run(int argc, char **argv, const driver::Environment *env);
/* the target of an -MT, or of an -MQ (quoted), behind those already in
   `targets`, as a job's own command line has them */
void depfile_target_add(char *targets, size_t size, const char *target,
                        bool quoted);
/* off: the jobs of this process read no file ahead on threads of their own,
   so that a job with no thread stays so (a process that forks in
   Environment::cxx_boundary); on, the default, also after it was off */
void read_ahead_set(bool on);
/* clang-scan-deps' command line, `-format=p1689 -- COMPILER ARGUMENTS`: where the compiler's begins (for job_run, with
 * Environment::module_scan), or 0 (driver/module-scan.cpp) */
int module_scan_command(int argc, char **argv);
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
