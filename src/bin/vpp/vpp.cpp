/*
 * vpp: the preprocessor alone (the driver is driver_job_run in driver/job.cpp), for parity tests.
 *
 *   vpp [--cmp REF.i] [-o OUT] CLANG-ARGS...
 *   vpp --cmp-files OURS REF      compare two -E outputs
 *   vpp --lint [-fsyntax-only] CLANG-ARGS...
 *                                 the front end alone plus the style checks: each
 *                                 file-scope function and object defined in the
 *                                 main file must carry its module's prefix
 *                                 (frontend/c/naming-lint.cpp; the option is parsed
 *                                 in driver/cmdline.cpp, off in every other run)
 *   vpp --rename-symbol FILE LINE:COL NEW [--commands F] [-j N]
 *                                 rename a C++ entity in every translation unit
 *                                 of compile_commands.json, checked by running
 *                                 them again on the edited text; the patch on
 *                                 stdout (rename-symbol.cpp, doc/vref.md)
 *   vpp --batch JOBS [-j N] [-C DIR] [--cmp]
 *                                 many TUs in one process on N threads (-j,
 *                                 else VCC_JOBS, else 6: the budget of the
 *                                 shared pool, nested emit included; one
 *                                 token cache, like vccd); JOBS has one TU per
 *                                 line: REF.i, then the args, all separated by
 *                                 \x1f.  Output is discarded unless --cmp
 *                                 (compare with REF.i).  Prints the wall time.
 *       --warm N   N untimed passes over all jobs first (warm token cache,
 *                  header cache and declaration cache; outputs discarded)
 *       --stats F  one line per job to F: status, ms, instructions, cycles,
 *                  and instructions in cc_translation_unit_run / codegen_unit_emit / object write
 *                  (tab separated, last column the main file); vbench.py
 *   VPP_WARM=N   N untimed passes first (fills the token cache; profiling)
 */
#include "port/fd.h"
#include "driver/options-help.h"
#include "rename-symbol.h"
#include "common/cmdlib.h"
#include <array>
#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <spawn.h>
#include <sys/wait.h>
#include "common/span.h"

extern char **environ;

#include "frontend/pp/pp.h"
#include "driver/declaration-cache.h"
#include "driver/driver.h"
#include "port/task.h"
#include "frontend/cplusplus/owned.h"
#include "port/image-zone.h"

struct VppJob {
    char **argv;
    int argc;
    int status;
    double milliseconds;
    port::Perf total_counters, phase_counters[driver::DriverPhaseCount];
};

static VppJob *vpp_jobs;
static int vpp_job_count, vpp_compare_mode, vpp_warmup;
static const char *vpp_batch_directory;

static double vpp_clock_seconds()
{
    timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int vpp_null_fd =
    -1; /* /dev/null: the jobs' output and (without VPP_BATCH_ERR) diagnostics */

/* one TU of the batch, on whichever thread of the pool takes it */
static void vpp_job_run(void *arg, size_t k)
{
    VppJob *j = &vpp_jobs[k];
    driver::Environment e = {.cwd = vpp_batch_directory,
                             .outfd = vpp_null_fd,
                             .errfd =
                                 getenv("VPP_BATCH_ERR") ? 2 : vpp_null_fd};
    port::Perf v0, ph0[driver::DriverPhaseCount];
    double t0;

    (void)arg;
    memcpy(ph0, driver::phase_counters,
           sizeof(ph0)); /* (per thread: the job's own work is the delta) */
    t0 = vpp_clock_seconds();
    v0 = port::performance_now();
    j->status = driver::job_run(j->argc, j->argv, &e);
    j->total_counters = port::performance_subtract(port::performance_now(), v0);
    j->milliseconds = (vpp_clock_seconds() - t0) * 1e3;
    for (int i = 0; i < driver::DriverPhaseCount; i++)
        j->phase_counters[i] =
            port::performance_subtract(driver::phase_counters[i], ph0[i]);
}

/* every job once, nthr at a time: the TUs on the shared pool (port/task.cpp),
   whose threads get a stack as large as main's, so that a TU nests as deep
   in a batch as it does alone; emit helpers (VCC_THREADS) come from the same
   budget, so they only run when TUs leave threads idle */
static void vpp_pass_run(int nthr)
{
    port::task_parallel_for(static_cast<size_t>(vpp_job_count), nthr,
                            vpp_job_run, nullptr, 0);
}

static int vpp_batch_run(const char *file, int nthr, const char *statsf)
{
    int fd = port::file_open(file, port::OPEN_READ);
    port::FileStat st;
    char *s, *e;
    double t0, wall, sum = 0;
    port::Perf tot = {.ins = 0, .cyc = 0},
               ph[driver::DriverPhaseCount] = {{.ins = 0, .cyc = 0}};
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
        vpp_job_count += *c == '\n';
    vpp_jobs = static_cast<VppJob *>(
        calloc(static_cast<size_t>(vpp_job_count), sizeof(*vpp_jobs)));
    vpp_job_count = 0;
    for (char *l = s; *l; l = e + 1) {
        int n = 1;
        char *ref, *c;
        VppJob *j;

        e = strchr(l, '\n');
        if (!e)
            break;
        *e = 0;
        for (c = l; *c; c++)
            n += *c == 0x1f;
        j = &vpp_jobs[vpp_job_count++];
        j->argv = static_cast<char **>(
            calloc(static_cast<size_t>(n) + 5, sizeof(char *)));
        ref = strsep(&l, "\x1f");
        j->argv[j->argc++] = "vpp";
        if (vpp_compare_mode) {
            j->argv[j->argc++] = "--cmp";
            j->argv[j->argc++] = ref;
        } else {
            j->argv[j->argc++] = "-o";
            j->argv[j->argc++] = "/dev/null";
        }
        while ((c = strsep(&l, "\x1f")))
            j->argv[j->argc++] = c;
    }
    if (nthr > 64)
        nthr = 64;
    if (nthr < 1)
        nthr = 1;
    port::task_budget_set(nthr);
    vpp_null_fd = port::file_open("/dev/null", port::OPEN_WRITE);
    for (int w = 0; w < vpp_warmup; w++)
        vpp_pass_run(nthr);
    t0 = vpp_clock_seconds();
    vpp_pass_run(nthr);
    wall = vpp_clock_seconds() - t0;
    for (int i = 0; i < vpp_job_count; i++) {
        sum += vpp_jobs[i].milliseconds;
        tot.ins += vpp_jobs[i].total_counters.ins;
        tot.cyc += vpp_jobs[i].total_counters.cyc;
        for (int k = 0; k < driver::DriverPhaseCount; k++) {
            ph[k].ins += vpp_jobs[i].phase_counters[k].ins;
            ph[k].cyc += vpp_jobs[i].phase_counters[k].cyc;
        }
        if (vpp_jobs[i].status) {
            if (bad++ < 10)
                fprintf(stderr, "failed: %s\n",
                        vpp_jobs[i].argv[vpp_jobs[i].argc - 1]);
        }
    }
    {
        char hs[512];

        pp::header_cache_statistics_format(hs, sizeof(hs));
        printf("%s\n", hs);
        driver::declaration_cache_statistics_format(hs, sizeof(hs));
        printf("%s\n", hs);
        cc::lazy_body_statistics(hs, sizeof(hs));
        printf("%s\n", hs);
        cc::replay_coverage_statistics(hs, sizeof(hs));
        if (*hs)
            printf("%s\n", hs);
    }
    {
        char ds[2048];

        cc::replay_statistics(ds, sizeof(ds));
        if (*ds)
            printf("%s\n", ds);
    }
    {
        rusage ru;

        getrusage(RUSAGE_SELF, &ru);
        printf("%d/%d ok; wall %.0f ms on %d threads, job sum %.0f ms; cpu "
               "user %.2f s sys %.2f s\n",
               vpp_job_count - bad, vpp_job_count, wall * 1e3, nthr, sum,
               ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6,
               ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6);
        printf(
            "perf: %llu instructions, %llu cycles (jobs); cc_run %llu, emit "
            "%llu, obj %llu instructions; emit %llu cycles\n",
            static_cast<unsigned long long>(tot.ins),
            static_cast<unsigned long long>(tot.cyc),
            static_cast<unsigned long long>(ph[driver::DriverPhaseCompile].ins),
            static_cast<unsigned long long>(ph[driver::DriverPhaseEmit].ins),
            static_cast<unsigned long long>(ph[driver::DriverPhaseObject].ins),
            static_cast<unsigned long long>(ph[driver::DriverPhaseEmit].cyc));
        if (driver::object_bytes)
            printf("-c: cc_run %.0f ms (codegen+as %.0f ms), finish+write %.0f "
                   "ms, %.1f MB objects\n",
                   driver::compile_nanoseconds / 1e6,
                   driver::emit_nanoseconds / 1e6,
                   driver::object_nanoseconds / 1e6,
                   driver::object_bytes / 1e6);
        if (driver::tokens_taken)
            printf("-c: %.1f M tokens to the parser, %.1f M skipped by the "
                   "decl cache; %.0f instructions per token\n",
                   driver::tokens_taken / 1e6, driver::tokens_skipped / 1e6,
                   static_cast<double>(ph[driver::DriverPhaseCompile].ins) /
                       (double)driver::tokens_taken);
    }
    if (statsf) {
        FILE *f = fopen(statsf, "w");

        if (!f) {
            perror(statsf);
            return 2;
        }
        for (int i = 0; i < vpp_job_count; i++) {
            VppJob *j = &vpp_jobs[i];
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
                        j->phase_counters[driver::DriverPhaseCompile].ins),
                    static_cast<unsigned long long>(
                        j->phase_counters[driver::DriverPhaseEmit].ins),
                    static_cast<unsigned long long>(
                        j->phase_counters[driver::DriverPhaseObject].ins),
                    mf);
        }
        fclose(f);
    }
    return bad != 0;
}

/* the link of driver_mingw_link_run: the vlink beside this program */
static int vpp_vlink_spawn(int argc, char **argv, void *ctx)
{
    char self[4096], path[4200];
    ptrdiff_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    pid_t pid;
    int st;

    (void)argc, (void)ctx;
    if (n <= 0 || !strrchr((self[n] = 0, self), '/')) {
        fprintf(stderr, "vcc: error: cannot find vlink\n");
        return 1;
    }
    *strrchr(self, '/') = 0;
    snprintf(path, sizeof path, "%s/vlink", self);
    argv[0] = path;
    if (posix_spawn(&pid, path, nullptr, nullptr, argv, environ)) {
        fprintf(stderr, "vcc: error: cannot run %s\n", path);
        return 1;
    }
    while (waitpid(pid, &st, 0) < 0)
        ;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

enum { OptCmpFiles = 1, OptBatch, OptJ, OptC, OptCmp, OptWarm, OptStats };
static constexpr common::CmdlibOption vpp_options[] = {
    {.id = OptCmpFiles,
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
    {.id = 0,
     .spelling = nullptr,
     .metavar = nullptr,
     .description = nullptr,
     .attached = false}};

/* the options an analysed prefix depends on (-fsigned-char, -D, -std=...):
   an image made with others is stale */
namespace
{
unsigned long long image_options_hash(int argc, char **argv)
{
    unsigned long long hash = 0xcbf29ce484222325ull;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strncmp(a, "-f", 2) && strncmp(a, "-m", 2) &&
            strncmp(a, "-std=", 5) && strncmp(a, "-O", 2) &&
            strncmp(a, "-D", 2) && strncmp(a, "-U", 2) && strncmp(a, "-g", 2) &&
            strncmp(a, "--target=", 9))
            continue;
        /* with the terminator, so that two options do not read as one; a
           separate -D or -U takes the next argument */
        int last = i;
        if (!strcmp(a, "-D") || !strcmp(a, "-U"))
            last++;
        for (; i <= last && i < argc; i++)
            for (const char *c = argv[i];; c++) {
                hash =
                    (hash ^ static_cast<unsigned char>(*c)) * 0x100000001b3ull;
                if (!*c)
                    break;
            }
        i--;
    }
    return hash;
}
} // namespace

/* -fpch-image, the first argument (doc/PLAN-pch.md P3): -include-pch F loads
   the memory image F.img when it was made from F as it is and from the same
   inputs, else this run writes it at the prefix's end (a bad or stale image
   falls back to the recipe).  Not passed on. */
namespace
{

/* compiles recurse (the front ends): the main thread's stack may grow as far
   as vccd's workers' (16 MiB), where the shell's usual 8 MiB ends a TU about
   1000 instantiations deep.  Linux grows it to the limit as it is touched;
   where that cannot be raised the stack guard keeps to what there is */
void stack_limit_raise()
{
    constexpr rlim_t wanted = 16u << 20;
    rlimit limit = {};
    if (getrlimit(RLIMIT_STACK, &limit) || limit.rlim_cur >= wanted)
        return;
    limit.rlim_cur = std::min(wanted, limit.rlim_max);
    setrlimit(RLIMIT_STACK, &limit);
}

} // namespace

int main(int argc, char **argv)
{
    stack_limit_raise();
    /* the zone comes first, so that every region and table of the job is
       in it */
    if (argc > 1 && !strcmp(argv[1], "-fpch-image")) {
        argv[1] = argv[0];
        argv++;
        argc--;
        static std::array<char, 4096> image_path;
        std::array<char, 4096> here;
        bool found = false;
        for (int i = 1; i + 1 < argc &&
                        port::path_current_directory(here.data(), here.size());
             i++) {
            if (strcmp(argv[i], "-include-pch"))
                continue;
            unsigned long long recipe =
                driver::pch_recipe_current(here.data(), argv[i + 1]);
            if (!recipe) {
                found = false;
                break;
            }
            port::image_id_salt = recipe ^ image_options_hash(argc, argv);
            snprintf(image_path.data(), image_path.size(), "%s.img",
                     argv[i + 1]);
            found = true;
        }
        /* a second prefix text is not part of the image; elsewhere vpp is
           position independent and an image's addresses would be stale */
        for (int i = 1; i < argc; i++)
            if (!strcmp(argv[i], "-include") || !strcmp(argv[i], "-imacros"))
                found = false;
#if !defined(__x86_64__) || !defined(__linux__)
        found = false;
#endif
        if (found && !port::path_access(image_path.data(), port::ACCESS_READ)) {
            if (port::image_load(image_path.data(), port::image_binary_id())) {
                port::image_zone_create(); /* stale: made again */
                port::image_set_output(image_path.data());
            }
        } else if (found) {
            port::image_zone_create();
            port::image_set_output(image_path.data());
        }
    }
    if (common::cmdlib_wants_help(argc, argv)) {
        common::cmdlib_print_help(
            "Usage: vpp [compiler options] INPUT | --batch LIST [OPTIONS]",
            vpp_options);
        driver::compiler_options_print();
        return 0;
    }

    if (argc > 1 && !strcmp(argv[1], "--rename-symbol"))
        return rename_symbol_main(argc - 2, argv + 2);

    driver::Environment e = {.outfd = 1, .errfd = 2};
    const char *w = getenv("VPP_WARM");

    int command =
        common::cmdlib_match(vpp_options, argc - 1, argv + 1, nullptr);
    if (argc == 4 && command == OptCmpFiles) {
        int fd = port::file_open(argv[2], port::OPEN_READ);
        port::FileStat st;

        if (fd < 0 || port::file_stat(fd, &st))
            return 2;
        const void *text = nullptr;
        if (!port::file_map_read(fd, static_cast<size_t>(st.st_size) + 1,
                                 &text))
            return 2;
        return driver::tokens_compare(static_cast<const char *>(text),
                                      static_cast<size_t>(st.st_size), argv[3]);
    }
    if (argc >= 3 && command == OptBatch) {
        int nthr = port::task_jobs_from_environment(6);
        const char *statsf = nullptr;

        for (int i = 3; i < argc; i++) {
            int option =
                common::cmdlib_match(vpp_options, argc - i, argv + i, nullptr);
            if (option == OptJ)
                nthr = atoi(argv[++i]);
            else if (option == OptC)
                vpp_batch_directory = argv[++i];
            else if (option == OptCmp)
                vpp_compare_mode = 1;
            else if (option == OptWarm)
                vpp_warmup = atoi(argv[++i]);
            else if (option == OptStats)
                statsf = argv[++i];
        }
        return vpp_batch_run(argv[2], nthr, statsf);
    }

    for (int r = w ? atoi(w) : 0; r > 0; r--) {
        driver::Environment q = {.outfd = -1, .errfd = 2};
        char *av[argc + 3];
        int n = 0;

        for (auto *entry : common::vspan(argv, argc))
            av[n++] = entry;
        av[n++] = "-o";
        av[n++] = "/dev/null";
        av[n] = nullptr;
        driver::job_run(n, av, &q);
    }
    if (driver::mingw_link_wanted(argc, argv))
        return driver::mingw_link_run(argc, argv, &e, vpp_vlink_spawn, nullptr);
    /* one job, then the process ends: its C++ tables need not be freed
       one object at a time (as clang's -disable-free) */
    cplusplus::process_ends_after_job = true;
    return driver::job_run(argc, argv, &e);
}
