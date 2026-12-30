/*
 * v++: the preprocessor alone (the driver is driver_job_run in driver/job.cpp), for parity tests.
 *
 *   v++ [--cmp REF.i] [-o OUT] CLANG-ARGS...
 *   v++ --cmp-files OURS REF      compare two -E outputs
 *   v++ --lint [-fsyntax-only] CLANG-ARGS...
 *                                 the front end alone plus the style checks: each
 *                                 file-scope function and object defined in the
 *                                 main file must carry its module's prefix
 *                                 (frontend/c/naming-lint.cpp; the option is parsed
 *                                 in driver/cmdline.cpp, off in every other run)
 *   v++ --batch JOBS [-j N] [-C DIR] [--cmp]
 *                                 many TUs in one process on N threads (-j,
 *                                 else VCC_JOBS, else 6: the budget of the
 *                                 shared pool, nested emit included; one
 *                                 token cache); JOBS has one TU per
 *                                 line: REF.i, then the args, all separated by
 *                                 \x1f.  Output is discarded unless --cmp
 *                                 (compare with REF.i).  Prints the wall time.
 *       --warm N   N untimed passes over all jobs first (warm token cache,
 *                  header cache and declaration cache; outputs discarded)
 *       --stats F  one line per job to F: status, ms, instructions, cycles,
 *                  and instructions in cc_translation_unit_run / codegen_unit_emit / object write
 *                  (tab separated, last column the main file); vbench.py
 *   VXX_WARM=N   N untimed passes first (fills the token cache; profiling)
 */
#include "port/path.h"
#include "port/cpu.h"
#include "port/resources.h"
#include "port/clock.h"
#include "port/phase-times.h"
#include "port/fd.h"
#include "port/response-files.h"
#include "driver/options-help.h"
#include "common/cmdlib.h"
#include "port/command-line-help.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "port/process.h"
#include "common/span.h"

#include "frontend/pp/pp.h"
#include "frontend/c/cc.h"
#include "driver/driver.h"
#include "port/task.h"
#include "frontend/cplusplus/owned.h"

namespace
{

/* an argument vector entry for a fixed string: argv holds char *, whose
   storage a literal is not */
static char *literal_argument(const char *text)
{
    return const_cast<char *>(
        text); /* const_cast: the callee only reads its arguments */
}

struct VppJob {
    char **argv = nullptr;
    int argc = 0;
    int status = 0;
    double milliseconds = 0;
    port::Perf total_counters{};
    port::PhaseCounters phase_counters;
};

static VppJob *vxx_jobs;
static int vxx_job_count, vxx_compare_mode, vxx_warmup, vxx_batch_err;
static const char *vxx_batch_directory;

static int vxx_null_fd =
    -1; /* /dev/null: the jobs' output and (without VXX_BATCH_ERR) diagnostics */

/* one TU of the batch, on whichever thread of the pool takes it */
static void vxx_job_run(void *arg, size_t k)
{
    VppJob *j = &vxx_jobs[k];
    driver::Environment e = {.cwd = vxx_batch_directory,
                             .outfd = vxx_null_fd,
                             .errfd = vxx_batch_err ? 2 : vxx_null_fd};
    port::Perf v0;
    port::PhaseCounters ph0;
    double t0 = 0.0;

    (void)arg;
    /* (per thread: the job's own work is the delta) */
    ph0 = port::phase_counters;
    t0 = port::clock_seconds();
    v0 = port::performance_now();
    j->status = driver::job_run(j->argc, j->argv, &e);
    j->total_counters = port::performance_subtract(port::performance_now(), v0);
    j->milliseconds = (port::clock_seconds() - t0) * 1e3;
    for (size_t i = 0; i < ph0.of.size(); i++)
        j->phase_counters.of[i] =
            port::performance_subtract(port::phase_counters.of[i], ph0.of[i]);
}

/* every job once, nthr at a time: the TUs on the shared pool (port/task.cpp),
   whose threads get a stack as large as main's, so that a TU nests as deep
   in a batch as it does alone; emit helpers (VCC_THREADS) come from the same
   budget, so they only run when TUs leave threads idle */
static void vxx_pass_run(int nthr)
{
    port::task_parallel_for(static_cast<size_t>(vxx_job_count), nthr,
                            vxx_job_run, nullptr, 0);
}

static int vxx_batch_run(const char *file, int nthr, const char *statsf)
{
    int fd = port::file_open_read(file);
    port::FileStat st{};
    char *s = nullptr, *e = nullptr;
    double t0 = 0.0, wall = 0.0, sum = 0;
    port::Perf tot = {.ins = 0, .cyc = 0};
    port::PhaseCounters ph;
    int bad = 0;

    if (fd < 0 || port::file_stat(fd, &st)) {
        perror(file);
        return 2;
    }
    s = static_cast<char *>(malloc(static_cast<size_t>(st.st_size) + 1));
    if (port::file_read_bytes(fd, s, static_cast<size_t>(st.st_size)) !=
        st.st_size)
        return 2;
    s[st.st_size] = 0;
    port::file_close(fd);
    for (char *c = s; *c; c++)
        vxx_job_count += *c == '\n';
    vxx_jobs = static_cast<VppJob *>(
        calloc(static_cast<size_t>(vxx_job_count), sizeof(*vxx_jobs)));
    vxx_job_count = 0;
    for (char *l = s; *l; l = e + 1) {
        int n = 1;
        char *ref = nullptr, *c = nullptr;
        VppJob *j = nullptr;

        e = strchr(l, '\n');
        if (!e)
            break;
        *e = 0;
        for (c = l; *c; c++)
            n += *c == 0x1f;
        j = &vxx_jobs[vxx_job_count++];
        j->argv = static_cast<char **>(
            calloc(static_cast<size_t>(n) + 5, sizeof(char *)));
        ref = strsep(&l, "\x1f");
        j->argv[j->argc++] = literal_argument("v++");
        if (vxx_compare_mode) {
            j->argv[j->argc++] = literal_argument("--cmp");
            j->argv[j->argc++] = ref;
        } else {
            j->argv[j->argc++] = literal_argument("-o");
            j->argv[j->argc++] = literal_argument("/dev/null");
        }
        while ((c = strsep(&l, "\x1f")))
            j->argv[j->argc++] = c;
    }
    common::keep_min(nthr, 64);
    common::keep_max(nthr, 1);
    port::task_budget_set(nthr);
    vxx_null_fd = port::file_open_write("/dev/null");
    for (int w = 0; w < vxx_warmup; w++)
        vxx_pass_run(nthr);
    t0 = port::clock_seconds();
    vxx_pass_run(nthr);
    wall = port::clock_seconds() - t0;
    for (int i = 0; i < vxx_job_count; i++) {
        sum += vxx_jobs[i].milliseconds;
        tot.ins += vxx_jobs[i].total_counters.ins;
        tot.cyc += vxx_jobs[i].total_counters.cyc;
        for (size_t k = 0; k < ph.of.size(); k++) {
            ph.of[k].ins += vxx_jobs[i].phase_counters.of[k].ins;
            ph.of[k].cyc += vxx_jobs[i].phase_counters.of[k].cyc;
        }
        if (vxx_jobs[i].status) {
            if (bad++ < 10)
                fprintf(stderr, "failed: %s\n",
                        vxx_jobs[i].argv[vxx_jobs[i].argc - 1]);
        }
    }
    {
        std::array<char, 512> hs;

        pp::header_cache_statistics_format(hs.data(), hs.size());
        printf("%s\n", hs.data());
        cc::declaration_cache_statistics_format(hs.data(), hs.size());
        printf("%s\n", hs.data());
        cc::lazy_body_statistics(hs.data(), hs.size());
        printf("%s\n", hs.data());
        cc::replay_coverage_statistics(hs.data(), hs.size());
        if (hs[0])
            printf("%s\n", hs.data());
    }
    {
        std::array<char, 2048> ds;

        cc::replay_statistics(ds.data(), ds.size());
        if (ds[0])
            printf("%s\n", ds.data());
    }
    {
        port::ResourceUsage ru = port::resource_usage();

        printf("%d/%d ok; wall %.0f ms on %d threads, job sum %.0f ms; cpu "
               "user %.2f s sys %.2f s\n",
               vxx_job_count - bad, vxx_job_count, wall * 1e3, nthr, sum,
               ru.user_seconds, ru.system_seconds);
        printf("perf: %llu instructions, %llu cycles (jobs); cc_run %llu, emit "
               "%llu, obj %llu instructions; emit %llu cycles\n",
               static_cast<unsigned long long>(tot.ins),
               static_cast<unsigned long long>(tot.cyc),
               static_cast<unsigned long long>(ph[port::Phase::Compile].ins),
               static_cast<unsigned long long>(ph[port::Phase::Emit].ins),
               static_cast<unsigned long long>(ph[port::Phase::Object].ins),
               static_cast<unsigned long long>(ph[port::Phase::Emit].cyc));
        if (driver::object_bytes)
            printf("-c: cc_run %.0f ms (codegen+as %.0f ms), finish+write %.0f "
                   "ms, %.1f MB objects\n",
                   port::compile_nanoseconds / 1e6,
                   port::emit_nanoseconds / 1e6, port::object_nanoseconds / 1e6,
                   driver::object_bytes / 1e6);
        if (driver::tokens_taken)
            printf("-c: %.1f M tokens to the parser, %.1f M skipped by the "
                   "decl cache; %.0f instructions per token\n",
                   driver::tokens_taken / 1e6, driver::tokens_skipped / 1e6,
                   static_cast<double>(ph[port::Phase::Compile].ins) /
                       static_cast<double>(driver::tokens_taken));
    }
    if (statsf) {
        FILE *f = fopen(statsf, "w");

        if (!f) {
            perror(statsf);
            return 2;
        }
        for (int i = 0; i < vxx_job_count; i++) {
            VppJob *j = &vxx_jobs[i];
            const char *mf = j->argv[j->argc - 1];

            for (int k = j->argc - 1; k > 0; k--)
                if (j->argv[k][0] != '-' &&
                    (strstr(j->argv[k], ".c") || strstr(j->argv[k], ".S"))) {
                    mf = j->argv[k];
                    break;
                }
            fprintf(f, "%d\t%.3f\t%llu\t%llu\t%llu\t%llu\t%llu\t%s\n",
                    j->status, j->milliseconds,
                    static_cast<unsigned long long>(j->total_counters.ins),
                    static_cast<unsigned long long>(j->total_counters.cyc),
                    static_cast<unsigned long long>(
                        j->phase_counters[port::Phase::Compile].ins),
                    static_cast<unsigned long long>(
                        j->phase_counters[port::Phase::Emit].ins),
                    static_cast<unsigned long long>(
                        j->phase_counters[port::Phase::Object].ins),
                    mf);
        }
        fclose(f);
    }
    return bad != 0;
}

/* the link of driver_mingw_link_run: the vlink beside this program */
static int vxx_vlink_spawn(int argc, char **argv, void *ctx)
{
    std::array<char, 4096> self;
    std::array<char, 4200> path;

    (void)argc, (void)ctx;
    if (port::process_executable(self.data(), self.size()) <= 0 ||
        !port::path_last_separator(self.data())) {
        fprintf(stderr, "vcc: error: cannot find vlink\n");
        return 1;
    }
    *port::path_last_separator(self.data()) = 0;
    snprintf(path.data(), path.size(), "%s/vlink", self.data());
    argv[0] = path.data();
    return port::process_run(path.data(), argv);
}

constexpr int OptCmpFiles = 1, OptBatch = 2, OptJ = 3, OptC = 4, OptCmp = 5,
              OptWarm = 6, OptStats = 7, OptBatchErr = 8;
constexpr auto vxx_options = std::to_array<common::CmdlibOption>(
    {{.id = OptCmpFiles,
      .spelling = "--cmp-files",
      .metavar = "FILE",
      .description = "Compare tokens with the second file.",
      .attached = false},
     {.id = OptBatch,
      .spelling = "--batch",
      .metavar = "LIST",
      .description = "Run the listed compiler jobs.",
      .attached = false},
     {.id = OptJ,
      .spelling = "-j",
      .metavar = "N",
      .description = "Batch worker count.",
      .attached = false},
     {.id = OptC,
      .spelling = "-C",
      .metavar = "DIR",
      .description = "Batch working directory.",
      .attached = false},
     {.id = OptCmp,
      .spelling = "--cmp",
      .metavar = nullptr,
      .description = "Compare batch outputs.",
      .attached = false},
     {.id = OptWarm,
      .spelling = "--warm",
      .metavar = "N",
      .description = "Set batch warmup count.",
      .attached = false},
     {.id = OptStats,
      .spelling = "--stats",
      .metavar = "FILE",
      .description = "Write batch statistics.",
      .attached = false},
     {.id = OptBatchErr,
      .spelling = "--batch-err",
      .metavar = nullptr,
      .description = "Forward batch job diagnostics to stderr.",
      .attached = false},
     {.id = 0,
      .spelling = nullptr,
      .metavar = nullptr,
      .description = nullptr,
      .attached = false}});

/* compiles recurse (the front ends): the main thread's stack may grow as far
   as a worker thread's (16 MiB), where the shell's usual 8 MiB ends a TU about
   1000 instantiations deep.  Linux grows it to the limit as it is touched;
   where that cannot be raised the stack guard keeps to what there is */
void stack_limit_raise()
{
    port::stack_limit_raise(16u << 20);
}

bool wants_help(int argc, char **argv, bool &show_hidden)
{
    if (argc != 2)
        return false;
    if (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) {
        show_hidden = false;
        return true;
    }
    if (!strcmp(argv[1], "--help-hidden")) {
        show_hidden = true;
        return true;
    }
    return false;
}

int run_cmp_files(const char *ours, const char *ref, bool use_cache)
{
    int fd = port::file_open_read(ours);
    port::FileStat st{};

    if (fd < 0 || port::file_stat(fd, &st))
        return 2;
    const void *text = nullptr;
    if (!port::file_map_read(fd, static_cast<size_t>(st.st_size) + 1, &text))
        return 2;
    return driver::tokens_compare(static_cast<const char *>(text),
                                  static_cast<size_t>(st.st_size), ref,
                                  use_cache);
}

int run_batch_command(int argc, char **argv)
{
    int nthr = port::task_jobs_from_environment(6);
    const char *statsf = nullptr;

    for (int i = 3; i < argc; i++) {
        int option = common::cmdlib_match(vxx_options.data(), argc - i,
                                          argv + i, nullptr);
        if (option == OptJ)
            nthr = atoi(argv[++i]);
        else if (option == OptC)
            vxx_batch_directory = argv[++i];
        else if (option == OptCmp)
            vxx_compare_mode = 1;
        else if (option == OptWarm)
            vxx_warmup = atoi(argv[++i]);
        else if (option == OptStats)
            statsf = argv[++i];
        else if (option == OptBatchErr)
            vxx_batch_err = 1;
    }
    return vxx_batch_run(argv[2], nthr, statsf);
}

} // namespace

int main(int argc, char **argv)
{
    stack_limit_raise();
    /* the zone comes first, so that every region and table of the job is
       in it */

    bool show_hidden = false;
    if (wants_help(argc, argv, show_hidden)) {
        port::cmdlib_print_help(
            "Usage: v++ [compiler options] INPUT | --batch LIST [OPTIONS]",
            vxx_options.data());
        driver::compiler_options_print(show_hidden);
        return 0;
    }

    int command =
        common::cmdlib_match(vxx_options.data(), argc - 1, argv + 1, nullptr);
    if (command == OptCmpFiles && (argc == 4 || argc == 5)) {
        bool use_cache = true;
        int first = 2;
        if (argc == 5 && !strcmp(argv[2], "--vcc-cmp-nocache")) {
            use_cache = false;
            first = 3;
        }
        if (first + 1 < argc)
            return run_cmp_files(argv[first], argv[first + 1], use_cache);
    }
    if (argc >= 3 && command == OptBatch)
        return run_batch_command(argc, argv);

    driver::Environment e = {.outfd = 1, .errfd = 2};
    if (int first = driver::module_scan_command(argc, argv)) {
        e.module_scan = true;
        cplusplus::process_ends_after_job = true;
        return driver::job_run(argc - first, argv + first, &e);
    }
    /* before asking whether to link: a -c may be in a response file */
    common::Owned<common::BlockArena<>> response_words;
    port::response_files_expand(&argc, &argv, port::CURRENT_DIR,
                                &response_words);
    if (driver::mingw_link_wanted(argc, argv))
        return driver::mingw_link_run(argc, argv, &e, vxx_vlink_spawn, nullptr);
    if (driver::linux_link_wanted(argc, argv))
        return driver::linux_link_run(argc, argv, &e, vxx_vlink_spawn, nullptr);
    if (driver::darwin_link_wanted(argc, argv))
        return driver::darwin_link_run(argc, argv, &e, vxx_vlink_spawn,
                                       nullptr);
    if (driver::wasm_link_wanted(argc, argv))
        return driver::wasm_link_run(argc, argv, &e, vxx_vlink_spawn, nullptr);
    const char *triple = nullptr;
    if (driver::link_requested(argc, argv, &triple)) {
        if (!triple)
            triple = "this host";
        fprintf(stderr,
                "vcc: error: v++ cannot link for %s: compile with -c and use "
                "a linker of that target\n",
                triple);
        return 1;
    }

    /* one job, then the process ends: its C++ tables need not be freed
       one object at a time (as clang's -disable-free) */
    cplusplus::process_ends_after_job = true;
    return driver::job_run(argc, argv, &e);
}
