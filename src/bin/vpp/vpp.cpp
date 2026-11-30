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
#include "driver/options-help.h"
#ifdef __cplusplus
#include "frontend/cplusplus/compile.h"
#endif
#include "rename-symbol.h"
#include "common/cmdlib.h"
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

typedef struct vpp_job {
    char **argv;
    int argc;
    int status;
    double milliseconds;
    vperf total_counters, phase_counters[DRIVER_PHASE_COUNT];
} vpp_job;

static vpp_job *vpp_jobs;
static int vpp_job_count, vpp_compare_mode, vpp_warmup;
static const char *vpp_batch_directory;

static double vpp_clock_seconds(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int vpp_null_fd =
    -1; /* /dev/null: the jobs' output and (without VPP_BATCH_ERR) diagnostics */

/* one TU of the batch, on whichever thread of the pool takes it */
static void vpp_job_run(void *arg, size_t k)
{
    vpp_job *j = &vpp_jobs[k];
    driver_environment e = {.cwd = vpp_batch_directory,
                            .outfd = vpp_null_fd,
                            .errfd = getenv("VPP_BATCH_ERR") ? 2 : vpp_null_fd};
    /* VPP_BATCH_OUT=DIR: each job's stdout in DIR/K.out (the harnesses
       compare a batch's outputs, bench/build/header-units.py) */
    const char *out_dir = getenv("VPP_BATCH_OUT");
    int out_fd = -1;
    size_t k_job = k;
    if (out_dir) {
        char path[4096];
        snprintf(path, sizeof path, "%s/%zu.out", out_dir, k);
        k_job = k;
        out_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
        if (out_fd >= 0)
            e.outfd = out_fd;
    }
    vperf v0, ph0[DRIVER_PHASE_COUNT];
    double t0;

    (void)arg;
    memcpy(ph0, driver_phase_counters,
           sizeof(ph0)); /* (per thread: the job's own work is the delta) */
    t0 = vpp_clock_seconds();
    v0 = vperformance_now();
    j->status = driver_job_run(j->argc, j->argv, &e);
    if (out_fd >= 0 && getenv("VPP_BATCH_HASH")) {
        /* VPP_BATCH_HASH: the output's FNV-1a hash and length in place of
           the output (Skia's dumps are too big to keep two sets of) */
        uint64_t h = 1469598103934665603ull;
        unsigned long long n = 0;
        char buf[1 << 16];
        ssize_t got;
        char hashed[4096];
        snprintf(hashed, sizeof hashed, "%s/%zu.out", out_dir, k_job);
        int rfd = open(hashed, O_RDONLY | O_CLOEXEC);
        while (rfd >= 0 && (got = read(rfd, buf, sizeof buf)) > 0) {
            for (ssize_t i = 0; i < got; i++) {
                h ^= (unsigned char)buf[i];
                h *= 1099511628211ull;
            }
            n += (unsigned long long)got;
        }
        if (rfd >= 0)
            close(rfd);
        if (ftruncate(out_fd, 0) == 0) {
            char line[64];
            int len = snprintf(line, sizeof line, "%016llx %llu\n",
                               (unsigned long long)h, n);
            if (pwrite(out_fd, line, (size_t)len, 0) < 0)
                j->status = 1;
        }
    }
    if (out_fd >= 0)
        close(out_fd);
    j->total_counters = vperformance_subtract(vperformance_now(), v0);
    j->milliseconds = (vpp_clock_seconds() - t0) * 1e3;
    for (int i = 0; i < DRIVER_PHASE_COUNT; i++)
        j->phase_counters[i] =
            vperformance_subtract(driver_phase_counters[i], ph0[i]);
}

/* every job once, nthr at a time: the TUs on the shared pool (port/task.cpp),
   whose threads get a stack as large as main's, so that a TU nests as deep
   in a batch as it does alone; emit helpers (VCC_THREADS) come from the same
   budget, so they only run when TUs leave threads idle */
static void vpp_pass_run(int nthr)
{
    vtask_parallel_for((size_t)vpp_job_count, nthr, vpp_job_run, NULL, 0);
}

static int vpp_batch_run(const char *file, int nthr, const char *statsf)
{
    int fd = open(file, O_RDONLY);
    struct stat st;
    char *s, *e;
    double t0, wall, sum = 0;
    vperf tot = {0, 0}, ph[DRIVER_PHASE_COUNT] = {{0, 0}};
    int bad = 0;

    if (fd < 0 || fstat(fd, &st)) {
        perror(file);
        return 2;
    }
    s = (char *)(malloc((size_t)st.st_size + 1));
    if (read(fd, s, (size_t)st.st_size) != st.st_size)
        return 2;
    s[st.st_size] = 0;
    close(fd);
    for (char *c = s; *c; c++)
        vpp_job_count += *c == '\n';
    vpp_jobs = (vpp_job *)(calloc((size_t)vpp_job_count, sizeof(*vpp_jobs)));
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
        j->argv = (char **)(calloc((size_t)n + 5, sizeof(char *)));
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
    vtask_budget_set(nthr);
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
        for (int k = 0; k < DRIVER_PHASE_COUNT; k++) {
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

        pp_header_cache_statistics_format(hs, sizeof(hs));
        printf("%s\n", hs);
        driver_declaration_cache_statistics_format(hs, sizeof(hs));
        printf("%s\n", hs);
        cc_lazy_body_statistics(hs, sizeof(hs));
        printf("%s\n", hs);
        cc_replay_coverage_statistics(hs, sizeof(hs));
        if (*hs)
            printf("%s\n", hs);
    }
    {
        char ds[2048];

        cc_replay_statistics(ds, sizeof(ds));
        if (*ds)
            printf("%s\n", ds);
    }
    {
        struct rusage ru;

        getrusage(RUSAGE_SELF, &ru);
        printf("%d/%d ok; wall %.0f ms on %d threads, job sum %.0f ms; cpu "
               "user %.2f s sys %.2f s\n",
               vpp_job_count - bad, vpp_job_count, wall * 1e3, nthr, sum,
               ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6,
               ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6);
        printf("perf: %llu instructions, %llu cycles (jobs); cc_run %llu, emit "
               "%llu, obj %llu instructions; emit %llu cycles\n",
               (unsigned long long)tot.ins, (unsigned long long)tot.cyc,
               (unsigned long long)ph[DRIVER_PHASE_COMPILE].ins,
               (unsigned long long)ph[DRIVER_PHASE_EMIT].ins,
               (unsigned long long)ph[DRIVER_PHASE_OBJECT].ins,
               (unsigned long long)ph[DRIVER_PHASE_EMIT].cyc);
        if (driver_object_bytes)
            printf("-c: cc_run %.0f ms (codegen+as %.0f ms), finish+write %.0f "
                   "ms, %.1f MB objects\n",
                   driver_compile_nanoseconds / 1e6,
                   driver_emit_nanoseconds / 1e6,
                   driver_object_nanoseconds / 1e6, driver_object_bytes / 1e6);
        if (driver_tokens_taken)
            printf("-c: %.1f M tokens to the parser, %.1f M skipped by the "
                   "decl cache; %.0f instructions per token\n",
                   driver_tokens_taken / 1e6, driver_tokens_skipped / 1e6,
                   (double)ph[DRIVER_PHASE_COMPILE].ins /
                       (double)driver_tokens_taken);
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
            fprintf(
                f, "%d\t%.3f\t%llu\t%llu\t%llu\t%llu\t%llu\t%s\n", j->status,
                j->milliseconds, (unsigned long long)j->total_counters.ins,
                (unsigned long long)j->total_counters.cyc,
                (unsigned long long)j->phase_counters[DRIVER_PHASE_COMPILE].ins,
                (unsigned long long)j->phase_counters[DRIVER_PHASE_EMIT].ins,
                (unsigned long long)j->phase_counters[DRIVER_PHASE_OBJECT].ins,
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
    if (posix_spawn(&pid, path, NULL, NULL, argv, environ)) {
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
static const cmdlib_option vpp_options[] = {
    {OPT_CMP_FILES, "--cmp-files", "FILE",
     "Compare tokens with the second file.", false},
    {OPT_BATCH, "--batch", "LIST", "Run the listed compiler jobs.", false},
    {OPT_J, "-j", "N", "Batch worker count.", false},
    {OPT_C, "-C", "DIR", "Batch working directory.", false},
    {OPT_CMP, "--cmp", NULL, "Compare batch outputs.", false},
    {OPT_WARM, "--warm", "N", "Set batch warmup count.", false},
    {OPT_STATS, "--stats", "FILE", "Write batch statistics.", false},
    {0, NULL, NULL, NULL, false}};

/*
 * --cxx-prefix-batch JOBS -j N ARGS (doc/PLAN-cxx-snapshot.md CS4, Linux and
 * macOS): ARGS is one compile with -fcxx-prefix=; JOBS has a line per TU, main
 * file \x1f object.  The process takes ARGS' job to the stop after the prefix,
 * then forks a child per line, N at a time; each child goes on with its file.
 * The parent never compiles past the stop.
 */
struct vpp_fork_batch {
    char **mains, **outputs;
    int count, width;
};

static void vpp_fork_at_boundary(void *context, struct driver_files *files)
{
    struct vpp_fork_batch *b = (struct vpp_fork_batch *)context;
    int running = 0, failed = 0, status;

    for (int i = 0; i < b->count || running;) {
        if (i < b->count && running < b->width) {
            pid_t child = fork();

            if (child < 0) {
                perror("vpp: fork");
                _exit(2);
            }
            if (!child) {
                files->main_file = b->mains[i];
                files->output_file = b->outputs[i];
                return;
            }
            running++;
            i++;
            continue;
        }
        if (wait(&status) < 0)
            _exit(2);
        running--;
        if (!WIFEXITED(status) || WEXITSTATUS(status))
            failed++;
    }
    if (failed)
        fprintf(stderr, "vpp: %d of %d jobs failed\n", failed, b->count);
    _exit(failed != 0);
}

static int vpp_fork_batch_run(int argc, char **argv)
{
    struct vpp_fork_batch b = {NULL, NULL, 0, atoi(argv[4])};
    FILE *f = fopen(argv[2], "r");
    char *line = NULL;
    size_t room = 0;
    ssize_t n;
    driver_environment e = {.outfd = 1, .errfd = 2};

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
        b.mains =
            (char **)(realloc(b.mains, (size_t)(b.count + 1) * sizeof(char *)));
        b.outputs = (char **)(realloc(b.outputs,
                                      (size_t)(b.count + 1) * sizeof(char *)));
        b.mains[b.count] = strdup(line);
        b.outputs[b.count] = strdup(tab + 1);
        b.count++;
    }
    free(line);
    fclose(f);
    if (b.width < 1)
        b.width = 1;
    e.cxx_boundary = vpp_fork_at_boundary;
    e.cxx_boundary_context = &b;
    argv[4] = argv[0];
    int status = driver_job_run(argc - 4, argv + 4, &e);
    return status;
}

/* one job on a thread with a stack of its own: the C++ analysis nests as
   deep as the templates it instantiates ([implimits]: 1024 levels), which a
   default 8 MB main stack reaches with no margin
   (src/test/cxx/run/instantiation-depth-1000.cpp) */
enum { VPP_JOB_STACK = 64 << 20 };

struct vpp_single_job {
    int argc;
    char **argv;
    driver_environment *env;
    int status;
};

static void *vpp_single_job_main(void *arg)
{
    struct vpp_single_job *j = (struct vpp_single_job *)arg;

    j->status = driver_job_run(j->argc, j->argv, j->env);
    return NULL;
}

static int vpp_job_run_large_stack(int argc, char **argv, driver_environment *e)
{
    struct vpp_single_job j = {argc, argv, e, 1};
    pthread_attr_t at;
    pthread_t t;

    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, VPP_JOB_STACK);
    if (pthread_create(&t, &at, vpp_single_job_main, &j)) {
        pthread_attr_destroy(&at);
        return driver_job_run(argc, argv, e);
    }
    pthread_attr_destroy(&at);
    pthread_join(t, NULL);
    return j.status;
}

int main(int argc, char **argv)
{
    if (cmdlib_wants_help(argc, argv)) {
        cmdlib_print_help(
            "Usage: vpp [compiler options] INPUT | --batch LIST [OPTIONS]",
            vpp_options);
        compiler_options_print();
        return 0;
    }

    if (argc > 1 && !strcmp(argv[1], "--rename-symbol"))
        return rename_symbol_main(argc - 2, argv + 2);
    if (argc > 5 && !strcmp(argv[1], "--cxx-prefix-batch") &&
        !strcmp(argv[3], "-j"))
        return vpp_fork_batch_run(argc, argv);

    driver_environment e = {.outfd = 1, .errfd = 2};
    const char *w = getenv("VPP_WARM");

    int command = cmdlib_match(vpp_options, argc - 1, argv + 1, NULL);
    if (argc == 4 && command == OPT_CMP_FILES) {
        int fd = open(argv[2], O_RDONLY);
        struct stat st;

        if (fd < 0 || fstat(fd, &st))
            return 2;
        return driver_tokens_compare(
            (const char *)(mmap(NULL, (size_t)st.st_size + 1, PROT_READ,
                                MAP_PRIVATE, fd, 0)),
            (size_t)st.st_size, argv[3]);
    }
    if (argc >= 3 && command == OPT_BATCH) {
        int nthr = vtask_jobs_from_environment(6);
        const char *statsf = NULL;

        for (int i = 3; i < argc; i++) {
            int option = cmdlib_match(vpp_options, argc - i, argv + i, NULL);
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
        int status = vpp_batch_run(argv[2], nthr, statsf);
#ifdef __cplusplus
        if (getenv("VPP_UNIT_STATS")) {
            char line[512];
            cplusplus_header_unit_stats(line, sizeof line);
            fprintf(stderr, "%s\n", line);
        }
#endif
        return status;
    }

    for (int r = w ? atoi(w) : 0; r > 0; r--) {
        driver_environment q = {.outfd = -1, .errfd = 2};
        char *av[argc + 3];
        int n = 0;

        for (auto entry : vspan(argv, argc))
            av[n++] = entry;
        av[n++] = "-o";
        av[n++] = "/dev/null";
        av[n] = NULL;
        driver_job_run(n, av, &q);
    }
    if (driver_mingw_link_wanted(argc, argv))
        return driver_mingw_link_run(argc, argv, &e, vpp_vlink_spawn, NULL);
    return vpp_job_run_large_stack(argc, argv, &e);
}
