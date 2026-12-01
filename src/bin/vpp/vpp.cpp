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
#include "frontend/cplusplus/owned.h"
#include "driver/options-help.h"
#include "rename-symbol.h"
#include "common/cmdlib.h"
#include <bit>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include "common/span.h"

extern char **environ;

#include "frontend/pp/pp.h"
#include "driver/declaration-cache.h"
#include "driver/driver.h"
#include "port/task.h"

struct vpp_job {
    char **argv;
    int argc;
    int status;
    double milliseconds;
    port::Perf total_counters, phase_counters[driver::DRIVER_PHASE_COUNT];
};

static vpp_job *vpp_jobs;
static int vpp_job_count, vpp_compare_mode, vpp_warmup;
static const char *vpp_batch_directory;

static double vpp_clock_seconds(void)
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
    vpp_job *j = &vpp_jobs[k];
    driver::Environment e = {.cwd = vpp_batch_directory,
                             .outfd = vpp_null_fd,
                             .errfd =
                                 getenv("VPP_BATCH_ERR") ? 2 : vpp_null_fd};
    port::Perf v0, ph0[driver::DRIVER_PHASE_COUNT];
    double t0;

    (void)arg;
    memcpy(ph0, driver::phase_counters,
           sizeof(ph0)); /* (per thread: the job's own work is the delta) */
    t0 = vpp_clock_seconds();
    v0 = port::performance_now();
    j->status = driver::job_run(j->argc, j->argv, &e);
    j->total_counters = port::performance_subtract(port::performance_now(), v0);
    j->milliseconds = (vpp_clock_seconds() - t0) * 1e3;
    for (int i = 0; i < driver::DRIVER_PHASE_COUNT; i++)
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
    int fd = open(file, O_RDONLY);
    struct stat st;
    char *s, *e;
    double t0, wall, sum = 0;
    port::Perf tot = {0, 0}, ph[driver::DRIVER_PHASE_COUNT] = {{0, 0}};
    int bad = 0;

    if (fd < 0 || fstat(fd, &st)) {
        perror(file);
        return 2;
    }
    s = static_cast<char *>(malloc(static_cast<size_t>(st.st_size) + 1));
    if (read(fd, s, static_cast<size_t>(st.st_size)) != st.st_size)
        return 2;
    s[st.st_size] = 0;
    close(fd);
    for (char *c = s; *c; c++)
        vpp_job_count += *c == '\n';
    vpp_jobs = static_cast<vpp_job *>(
        calloc(static_cast<size_t>(vpp_job_count), sizeof(*vpp_jobs)));
    vpp_job_count = 0;
    for (char *l = s; *l; l = e + 1) {
        int n = 1;
        char *ref, *c;
        vpp_job *j;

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
    vpp_null_fd = open("/dev/null", O_WRONLY);
    for (int w = 0; w < vpp_warmup; w++)
        vpp_pass_run(nthr);
    t0 = vpp_clock_seconds();
    vpp_pass_run(nthr);
    wall = vpp_clock_seconds() - t0;
    for (int i = 0; i < vpp_job_count; i++) {
        sum += vpp_jobs[i].milliseconds;
        tot.ins += vpp_jobs[i].total_counters.ins;
        tot.cyc += vpp_jobs[i].total_counters.cyc;
        for (int k = 0; k < driver::DRIVER_PHASE_COUNT; k++) {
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
            static_cast<unsigned long long>(
                ph[driver::DRIVER_PHASE_COMPILE].ins),
            static_cast<unsigned long long>(ph[driver::DRIVER_PHASE_EMIT].ins),
            static_cast<unsigned long long>(
                ph[driver::DRIVER_PHASE_OBJECT].ins),
            static_cast<unsigned long long>(ph[driver::DRIVER_PHASE_EMIT].cyc));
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
                   static_cast<double>(ph[driver::DRIVER_PHASE_COMPILE].ins) /
                       (double)driver::tokens_taken);
    }
    if (statsf) {
        FILE *f = fopen(statsf, "w");

        if (!f) {
            perror(statsf);
            return 2;
        }
        for (int i = 0; i < vpp_job_count; i++) {
            vpp_job *j = &vpp_jobs[i];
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
                        j->phase_counters[driver::DRIVER_PHASE_COMPILE].ins),
                    static_cast<unsigned long long>(
                        j->phase_counters[driver::DRIVER_PHASE_EMIT].ins),
                    static_cast<unsigned long long>(
                        j->phase_counters[driver::DRIVER_PHASE_OBJECT].ins),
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
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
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

enum {
    OPT_CMP_FILES = 1,
    OPT_BATCH,
    OPT_J,
    OPT_C,
    OPT_CMP,
    OPT_WARM,
    OPT_STATS
};
static const common::cmdlib_option vpp_options[] = {
    {OPT_CMP_FILES, "--cmp-files", "FILE",
     "Compare tokens with the second file.", false},
    {OPT_BATCH, "--batch", "LIST", "Run the listed compiler jobs.", false},
    {OPT_J, "-j", "N", "Batch worker count.", false},
    {OPT_C, "-C", "DIR", "Batch working directory.", false},
    {OPT_CMP, "--cmp", nullptr, "Compare batch outputs.", false},
    {OPT_WARM, "--warm", "N", "Set batch warmup count.", false},
    {OPT_STATS, "--stats", "FILE", "Write batch statistics.", false},
    {0, nullptr, nullptr, nullptr, false}};

/*
 * --cxx-prefix-batch JOBS -j N ARGS (doc/PLAN-cxx-snapshot.md CS4, Linux and
 * macOS): ARGS is one compile with -fcxx-prefix=; JOBS has a line per TU, main
 * file \x1f object [\x1f depfile \x1f depfile's target].  With a depfile
 * field (it may be empty) the caller is a build runner: a child's output goes
 * to OBJECT.vbuild-log and the parent prints "done INDEX STATUS" for each.
 * The process takes ARGS' job to the stop after the prefix,
 * then forks a child per line, N at a time; each child goes on with its file.
 * The parent never compiles past the stop.
 */
/* A child forked after the prefix frees nothing: freeing the heap at its
   end writes into every chunk's header, which copies the parent's pages.
   Its memory goes with it when it exits.  Not under a sanitizer, whose own
   free must see every block. */
#if defined(__GLIBC__) && !defined(__SANITIZE_ADDRESS__) &&                    \
    !defined(__SANITIZE_THREAD__)
static bool vpp_child_frees_nothing = false;
extern "C" void vpp_libc_free(void *pointer) __asm__("__libc_free");
extern "C" void free(void *pointer)
{
    if (!vpp_child_frees_nothing)
        vpp_libc_free(pointer);
}
namespace
{
void vpp_child_keeps_memory()
{
    vpp_child_frees_nothing = true;
    cplusplus::process_ends_after_job = true;
}
} // namespace
#else
namespace
{
void vpp_child_keeps_memory()
{
}
} // namespace
#endif

namespace
{
/* a child's diagnostics, kept apart from its siblings' */
void vpp_child_log(const char *object)
{
    char path[4096];
    snprintf(path, sizeof path, "%s.vbuild-log", object);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    dup2(fd, 1);
    dup2(fd, 2);
    close(fd);
}
} // namespace

struct vpp_fork_batch {
    char **mains, **outputs, **depfiles, **targets;
    pid_t *pids;
    int count, width;
};

/* the parent's writable anonymous memory collapsed into huge pages before
   the forks, so that a fork copies and an exit tears down fewer page table
   entries; only speed depends on it (doc/PLAN-header-units.md) */
namespace
{
void vpp_collapse_parent()
{
#ifdef __linux__
    FILE *maps = fopen("/proc/self/maps", "r");
    char line[512];
    const uintptr_t huge = uintptr_t(2) << 20;
    while (maps && fgets(line, sizeof line, maps)) {
        unsigned long a, e;
        char perms[8], name[256] = "";
        if (sscanf(line, "%lx-%lx %7s %*s %*s %*s %255s", &a, &e, perms, name) <
            3)
            continue;
        if (perms[1] != 'w' || perms[3] != 'p' ||
            (name[0] && strcmp(name, "[heap]")))
            continue;
        uintptr_t from = (a + huge - 1) & ~(huge - 1), to = e & ~(huge - 1);
        if (to <= from)
            continue;
        (void)madvise(std::bit_cast<void *>(from), to - from, MADV_HUGEPAGE);
#ifdef MADV_COLLAPSE
        (void)madvise(std::bit_cast<void *>(from), to - from, MADV_COLLAPSE);
#endif
    }
    if (maps)
        fclose(maps);
#endif
}
} // namespace

static void vpp_fork_at_boundary(void *context, driver::Files *files)
{
    vpp_fork_batch *b = static_cast<vpp_fork_batch *>(context);
    int running = 0, failed = 0, status;

    vpp_collapse_parent();
    for (int i = 0; i < b->count || running;) {
        if (i < b->count && running < b->width) {
            pid_t child = fork();

            if (child < 0) {
                perror("vpp: fork");
                _exit(2);
            }
            if (!child) {
                vpp_child_keeps_memory();
                files->main_file = b->mains[i];
                files->output_file = b->outputs[i];
                if (b->depfiles[i]) {
                    vpp_child_log(b->outputs[i]);
                    files->depfile = nullptr;
                    if (b->depfiles[i][0]) {
                        files->depfile = b->depfiles[i];
                        files->depfile_target = b->targets[i];
                    }
                }
                return;
            }
            b->pids[i] = child;
            running++;
            i++;
            continue;
        }
        pid_t done = wait(&status);
        if (done < 0)
            _exit(2);
        running--;
        bool bad = !WIFEXITED(status) || WEXITSTATUS(status);
        if (bad)
            failed++;
        for (int k = 0; k < i; k++)
            if (b->pids[k] == done && b->depfiles[k])
                dprintf(1, "done %d %d\n", k, static_cast<int>(bad));
    }
    if (failed)
        fprintf(stderr, "vpp: %d of %d jobs failed\n", failed, b->count);
    _exit(failed != 0);
}

static int vpp_fork_batch_run(int argc, char **argv)
{
    vpp_fork_batch b = {nullptr, nullptr, nullptr,      nullptr,
                        nullptr, 0,       atoi(argv[4])};
    FILE *f = fopen(argv[2], "r");
    char *line = nullptr;
    size_t room = 0;
    ssize_t n;
    driver::Environment e = {.outfd = 1, .errfd = 2};

    if (!f) {
        perror(argv[2]);
        return 2;
    }
    while ((n = getline(&line, &room, f)) > 0) {
        char *tab;

        if (line[n - 1] == '\n')
            line[n - 1] = 0;
        tab = strchr(line, 0x1f);
        if (!tab)
            continue;
        *tab = 0;
        b.mains = static_cast<char **>(realloc(
            b.mains, static_cast<size_t>(b.count + 1) * sizeof(char *)));
        b.outputs = static_cast<char **>(realloc(
            b.outputs, static_cast<size_t>(b.count + 1) * sizeof(char *)));
        b.depfiles = static_cast<char **>(realloc(
            b.depfiles, static_cast<size_t>(b.count + 1) * sizeof(char *)));
        b.targets = static_cast<char **>(realloc(
            b.targets, static_cast<size_t>(b.count + 1) * sizeof(char *)));
        b.pids = static_cast<pid_t *>(
            realloc(b.pids, static_cast<size_t>(b.count + 1) * sizeof(pid_t)));
        char *dep = strchr(tab + 1, 0x1f), *target = nullptr;
        if (dep) {
            *dep++ = 0;
            target = strchr(dep, 0x1f);
            if (target)
                *target++ = 0;
        }
        b.mains[b.count] = strdup(line);
        b.outputs[b.count] = strdup(tab + 1);
        b.depfiles[b.count] = nullptr;
        b.targets[b.count] = nullptr;
        if (dep && target) {
            b.depfiles[b.count] = strdup(dep);
            b.targets[b.count] = strdup(target);
        }
        b.count++;
    }
    free(line);
    fclose(f);
    if (b.width < 1)
        b.width = 1;
    e.cxx_boundary = vpp_fork_at_boundary;
    e.cxx_boundary_context = &b;
    argv[4] = argv[0];
    int status = driver::job_run(argc - 4, argv + 4, &e);
    return status;
}

int main(int argc, char **argv)
{
    if (common::cmdlib_wants_help(argc, argv)) {
        common::cmdlib_print_help(
            "Usage: vpp [compiler options] INPUT | --batch LIST [OPTIONS]",
            vpp_options);
        driver::compiler_options_print();
        return 0;
    }

    if (argc > 1 && !strcmp(argv[1], "--rename-symbol"))
        return rename_symbol_main(argc - 2, argv + 2);
    if (argc > 5 && !strcmp(argv[1], "--cxx-prefix-batch") &&
        !strcmp(argv[3], "-j"))
        return vpp_fork_batch_run(argc, argv);

    driver::Environment e = {.outfd = 1, .errfd = 2};
    const char *w = getenv("VPP_WARM");

    int command =
        common::cmdlib_match(vpp_options, argc - 1, argv + 1, nullptr);
    if (argc == 4 && command == OPT_CMP_FILES) {
        int fd = open(argv[2], O_RDONLY);
        struct stat st;

        if (fd < 0 || fstat(fd, &st))
            return 2;
        return driver::tokens_compare(
            static_cast<const char *>(mmap(nullptr,
                                           static_cast<size_t>(st.st_size) + 1,
                                           PROT_READ, MAP_PRIVATE, fd, 0)),
            static_cast<size_t>(st.st_size), argv[3]);
    }
    if (argc >= 3 && command == OPT_BATCH) {
        int nthr = port::task_jobs_from_environment(6);
        const char *statsf = nullptr;

        for (int i = 3; i < argc; i++) {
            int option =
                common::cmdlib_match(vpp_options, argc - i, argv + i, nullptr);
            if (option == OPT_J)
                nthr = atoi(argv[++i]);
            else if (option == OPT_C)
                vpp_batch_directory = argv[++i];
            else if (option == OPT_CMP)
                vpp_compare_mode = 1;
            else if (option == OPT_WARM)
                vpp_warmup = atoi(argv[++i]);
            else if (option == OPT_STATS)
                statsf = argv[++i];
        }
        return vpp_batch_run(argv[2], nthr, statsf);
    }

    for (int r = w ? atoi(w) : 0; r > 0; r--) {
        driver::Environment q = {.outfd = -1, .errfd = 2};
        char *av[argc + 3];
        int n = 0;

        for (auto entry : common::vspan(argv, argc))
            av[n++] = entry;
        av[n++] = "-o";
        av[n++] = "/dev/null";
        av[n] = nullptr;
        driver::job_run(n, av, &q);
    }
    if (driver::mingw_link_wanted(argc, argv))
        return driver::mingw_link_run(argc, argv, &e, vpp_vlink_spawn, nullptr);
    return driver::job_run(argc, argv, &e);
}
