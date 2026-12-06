/*
 * The thread pool and the CPU budget behind task.h; the design and its
 * reasons are doc/quality/WORK-scheduler.md.
 *
 * One mutex guards everything that decides who runs: the open loops that
 * still want helpers, the job queue, the idle stack, the running count.  It
 * is taken at a loop's start and end, at a job's start and end, and around
 * blocking regions: never per item (items are handed out by each loop's
 * atomic index).  Work is assigned to a thread under the mutex before the
 * thread is woken, and the running count goes up at assignment, so a wake
 * is never wasted and the budget is never overshot by pool threads.
 *
 * Order of work for a thread that becomes free: the newest open loop first
 * (a nested loop is on the path of the item that started it), then the
 * oldest queued job.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_getaffinity, CPU_COUNT */
#endif
#include <array>
#include "common/literal.h"
#include <pthread.h>
#include <sched.h>
#include <atomic>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

#include "port/task.h"

constexpr auto VTASK_MAX_THREADS = 512;

namespace port
{

struct TaskLoop {
    port::TaskItemFn *fn;
    void *arg;
    size_t n;
    std::atomic<size_t> next;
    /* items taken per claim of next: 1, or for VTASK_SMALL_ITEMS about
       VTASK_CLAIM_NS of them (one atomic add per item was 42% of linking
       V8's mksnapshot, its threads contending for the index) */
    size_t chunk;
    int want;                  /* helpers still wanted (under mu) */
    int active;                /* helpers assigned and not done (under mu) */
    pthread_cond_t done;       /* active reached 0 */
    port::TaskLoop *next_open; /* in open_loops while want > 0 */
};

struct TaskThread {
    pthread_cond_t wake;
    port::TaskThread *next_idle;
    int index;
    bool assigned; /* work below is set; the thread is counted in running */
    port::TaskLoop *loop; /* help this loop, or */
    port::TaskFn *job_fn; /* run this job */
    void *job_arg;
};

struct TaskJob {
    port::TaskFn *fn;
    void *arg;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t idle_jobs =
    PTHREAD_COND_INITIALIZER; /* no job queued or running */
static port::TaskLoop *open_loops;
static port::TaskThread *idle_top;
static std::array<port::TaskThread *, VTASK_MAX_THREADS> threads;
static int nthreads, budget, running, blocked, nidle, jobs_running;
static unsigned long nwakes, njobs;
static port::TaskJob *jobq;
static size_t jobq_head, jobq_tail, jobq_cap; /* ring, cap a power of two */
static size_t stack_size;
static bool stack_fixed;

static _Thread_local port::TaskThread *self;
static _Thread_local int counted; /* this thread is in running */
static _Thread_local int blocking_depth;
static _Thread_local bool
    blocking_released; /* the outermost region gave the slot back */

/* ---------------- the machine ---------------- */

#ifdef __linux__
/* the cgroup's CPU quota rounded up, 0 if none: v2 cpu.max, then v1 */
static int cgroup_quota()
{
    FILE *f;
    long long q = -1, p = 0;

    if ((f = fopen("/sys/fs/cgroup/cpu.max", "r"))) {
        std::array<char, 32> word;

        if (fscanf(f, "%31s %lld", word.data(), &p) == 2 &&
            strcmp(word.data(), "max"))
            q = atoll(word.data());
        fclose(f);
    } else {
        static const char *const dirs[] = {"/sys/fs/cgroup/cpu",
                                           "/sys/fs/cgroup/cpu,cpuacct"};

        for (size_t d = 0; d < sizeof dirs / sizeof *dirs && q < 0; d++) {
            std::array<char, 96> path;

            snprintf(path.data(), sizeof path, "%s/cpu.cfs_quota_us", dirs[d]);
            if (!(f = fopen(path.data(), "r")))
                continue;
            if (fscanf(f, "%lld", &q) != 1)
                q = -1;
            fclose(f);
            snprintf(path.data(), sizeof path, "%s/cpu.cfs_period_us", dirs[d]);
            if ((f = fopen(path.data(), "r"))) {
                if (fscanf(f, "%lld", &p) != 1)
                    p = 0;
                fclose(f);
            }
        }
    }
    if (q <= 0 || p <= 0)
        return 0;
    return static_cast<int>((q + p - 1) / p);
}
#endif

static port::TaskCpus cpus_probe()
{
    port::TaskCpus c = {.performance = 0, .efficiency = 0, .granted = 0};
#ifdef __APPLE__
    int v;
    size_t len = sizeof v;

    if (!sysctlbyname("hw.perflevel0.physicalcpu", &v, &len, NULL, 0) && v > 0)
        c.performance = v;
    len = sizeof v;
    if (!sysctlbyname("hw.perflevel1.physicalcpu", &v, &len, NULL, 0) && v > 0)
        c.efficiency = v;
    len = sizeof v;
    if (!sysctlbyname("hw.activecpu", &v, &len, NULL, 0) && v > 0)
        c.granted = v;
#elif defined(__linux__)
    {
        cpu_set_t set;
        int quota = cgroup_quota();

        if (!sched_getaffinity(0, sizeof set, &set))
            c.granted = CPU_COUNT(&set);
        if (quota > 0 && (c.granted <= 0 || quota < c.granted))
            c.granted = quota;
    }
#endif
    if (c.granted <= 0)
        c.granted = static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN));
    if (c.granted <= 0)
        c.granted = 4;
    if (c.efficiency >= c.granted)
        c.efficiency = 0;
    if (c.performance <= 0 || c.performance > c.granted)
        c.performance = c.granted - c.efficiency;
    return c;
}

static port::TaskCpus cpus;
static pthread_once_t cpus_once = PTHREAD_ONCE_INIT;

static void cpus_init()
{
    cpus = cpus_probe();
}

port::TaskCpus task_cpus_probe()
{
    pthread_once(&cpus_once, cpus_init);
    return cpus;
}

/* ---------------- the budget ---------------- */

/* (under mu) */
static int budget_locked()
{
    if (budget <= 0)
        budget = port::task_cpus_probe().granted;
    return budget;
}

int task_budget()
{
    pthread_mutex_lock(&mu);
    int b = budget_locked();
    pthread_mutex_unlock(&mu);
    return b;
}

static void dispatch_locked();

void task_budget_set(int n)
{
    pthread_mutex_lock(&mu);
    budget = n > 0 ? n : port::task_cpus_probe().granted;
    dispatch_locked();
    pthread_mutex_unlock(&mu);
}

int task_jobs_from_environment(int fallback)
{
    const char *s = getenv("VCC_JOBS");
    char *end;
    long n;

    if (!s || !*s)
        return fallback;
    n = strtol(s, &end, 10);
    if (*end || n <= 0 || n > 4096) {
        return fallback;
    } else {
        return static_cast<int>(n);
    }
}

void task_stack_size_set(size_t bytes)
{
    pthread_mutex_lock(&mu);
    if (!stack_fixed)
        stack_size = bytes;
    pthread_mutex_unlock(&mu);
}

/* the main thread's stack: its rlimit (8 MB by default), at least 1 MB */
static size_t main_stack_size()
{
    rlimit rl;
    size_t s = static_cast<size_t>(8) << 20;

    if (!getrlimit(RLIMIT_STACK, &rl) && rl.rlim_cur != RLIM_INFINITY &&
        rl.rlim_cur > 0) {
        if (rl.rlim_cur > (static_cast<rlim_t>(1) << 30)) {
            s = static_cast<size_t>(1) << 30;
        } else {
            s = static_cast<size_t>(rl.rlim_cur);
        }
    }
    if (s < (static_cast<size_t>(1) << 20)) {
        return static_cast<size_t>(1) << 20;
    } else {
        return s;
    }
}

/* ---------------- threads ---------------- */

static void *thread_main(void *arg);

/* a new pool thread, asleep with nothing assigned; NULL at the cap or if
   the system refuses (under mu) */
static port::TaskThread *thread_create_locked()
{
    port::TaskThread *t;
    pthread_attr_t at;
    pthread_t th;

    if (nthreads >= VTASK_MAX_THREADS ||
        !(t = static_cast<port::TaskThread *>(calloc(1, sizeof(*t)))))
        return nullptr;
    if (!stack_fixed) {
        stack_fixed = true;
        if (!stack_size)
            stack_size = main_stack_size();
    }
    pthread_cond_init(&t->wake, nullptr);
    t->index = nthreads;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, stack_size);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &at, thread_main, t)) {
        pthread_attr_destroy(&at);
        pthread_cond_destroy(&t->wake);
        free(t);
        return nullptr;
    }
    pthread_attr_destroy(&at);
    threads[static_cast<size_t>(nthreads++)] = t;
    return t;
}

/* is there work a free thread could take? (under mu) */
static bool demand_locked()
{
    return open_loops || jobq_head != jobq_tail;
}

/* give t the most urgent work: the newest open loop, else the oldest job;
   t is then counted in running (under mu, demand_locked() true) */
static void assign_locked(port::TaskThread *t)
{
    port::TaskLoop *l = open_loops;

    if (l) {
        t->loop = l;
        l->active++;
        if (--l->want == 0)
            open_loops = l->next_open;
    } else {
        port::TaskJob *j = &jobq[jobq_head++ & (jobq_cap - 1)];

        t->job_fn = j->fn;
        t->job_arg = j->arg;
        jobs_running++;
    }
    t->assigned = true;
    running++;
}

/* wake (or create) threads for waiting work while the budget allows (under mu) */
static void dispatch_locked()
{
    while (demand_locked() && running < budget_locked()) {
        port::TaskThread *t = idle_top;

        if (t) {
            idle_top = t->next_idle;
            nidle--;
        } else if (nthreads >= budget + blocked ||
                   !(t = thread_create_locked())) {
            return;
        }
        assign_locked(t);
        nwakes++;
        pthread_cond_signal(&t->wake);
    }
}

static void loop_run(port::TaskLoop *l)
{
    size_t i;

    while ((i = std::atomic_fetch_add_explicit(
                &l->next, l->chunk, std::memory_order_relaxed)) < l->n) {
        size_t end = l->n;
        if (l->chunk < end - i)
            end = i + l->chunk;
        for (; i < end; i++)
            l->fn(l->arg, i);
    }
}

static void *thread_main(void *arg)
{
    auto *t = static_cast<port::TaskThread *>(arg);

    self = t;
    pthread_mutex_lock(&mu);
    for (;;) {
        port::TaskLoop *l;
        port::TaskFn *fn;
        void *fa;

        while (!t->assigned)
            pthread_cond_wait(&t->wake, &mu);
        l = t->loop;
        fn = t->job_fn;
        fa = t->job_arg;
        t->loop = nullptr;
        t->job_fn = nullptr;
        t->assigned = false;
        pthread_mutex_unlock(&mu);
        counted = 1;
        if (l)
            loop_run(l);
        else
            fn(fa);
        counted = 0;
        pthread_mutex_lock(&mu);
        if (l) {
            if (--l->active == 0)
                pthread_cond_signal(&l->done);
        } else if (--jobs_running == 0 && jobq_head == jobq_tail) {
            pthread_cond_broadcast(&idle_jobs);
        }
        running--;
        if (demand_locked() && running < budget_locked()) {
            assign_locked(t); /* straight on, without sleeping */
            continue;
        }
        t->next_idle = idle_top;
        idle_top = t;
        nidle++;
    }
    /* not reached: the loop above never ends */
}

/* ---------------- loops ---------------- */

static uint64_t clock_ns()
{
    timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000u +
           static_cast<uint64_t>(ts.tv_nsec);
}

/* VTASK_SMALL_ITEMS: waking a thread costs about as much as 50 us of work */
#define VTASK_PROBE_NS 30000u
constexpr auto VTASK_HELPER_NS = 60000u;
/* a claim of small items: about this much work, and at least this many claims per thread */
constexpr auto VTASK_CLAIM_NS = 5000u;
constexpr auto VTASK_CLAIMS_PER_THREAD = 8u;

void task_parallel_for(size_t n, int width, port::TaskItemFn *fn, void *arg,
                       unsigned flags)
{
    port::TaskLoop l;
    size_t i = 0;
    size_t chunk = 1;
    int helpers;
    bool outside;

    if (n == 0)
        return;
    if (width <= 0)
        width = port::task_budget();
    if (width <= 1 || n == 1) {
        for (; i < n; i++)
            fn(arg, i);
        return;
    }
    if (flags & port::VTASK_SMALL_ITEMS) {
        uint64_t t0 = clock_ns(), el, left, w;

        do {
            fn(arg, i++);
            el = clock_ns() - t0;
        } while (i < n && el < VTASK_PROBE_NS);
        if (i == n)
            return;
        /* the cost of the items left, by the cost of those run */
        left = static_cast<uint64_t>(n - i) * (el / i + 1);
        w = left / VTASK_HELPER_NS;
        chunk = VTASK_CLAIM_NS / (el / i + 1);
        if (w > static_cast<uint64_t>(width - 1)) {
            helpers = width - 1;
        } else {
            helpers = static_cast<int>(w);
        }
    } else {
        helpers = width - 1;
    }
    if (static_cast<size_t>(helpers) > n - i - 1)
        helpers = static_cast<int>(n - i - 1);
    if (helpers <= 0) {
        for (; i < n; i++)
            fn(arg, i);
        return;
    }
    {
        size_t most = (n - i) / (VTASK_CLAIMS_PER_THREAD *
                                 (static_cast<size_t>(helpers) + 1));
        if (chunk > most)
            chunk = most;
        if (chunk < 1)
            chunk = 1;
    }
    l.fn = fn;
    l.arg = arg;
    l.n = n;
    l.chunk = chunk;
    std::atomic_init(&l.next, i);
    l.want = helpers;
    l.active = 0;
    pthread_cond_init(&l.done, nullptr);
    pthread_mutex_lock(&mu);
    outside = !counted;
    if (outside) {
        running++;
        counted = 1;
    }
    l.next_open = open_loops;
    open_loops = &l;
    dispatch_locked();
    pthread_mutex_unlock(&mu);

    loop_run(&l);

    pthread_mutex_lock(&mu);
    if (l.want > 0) { /* helpers that never came: not waited for */
        port::TaskLoop **p = &open_loops;

        while (*p != &l)
            p = &(*p)->next_open;
        *p = l.next_open;
        l.want = 0;
    }
    while (l.active)
        pthread_cond_wait(&l.done, &mu);
    if (outside) {
        running--;
        counted = 0;
        dispatch_locked();
    }
    pthread_mutex_unlock(&mu);
    pthread_cond_destroy(&l.done);
}

/* ---------------- jobs ---------------- */

void task_spawn(port::TaskFn *fn, void *arg)
{
    pthread_mutex_lock(&mu);
    if (jobq_tail - jobq_head == jobq_cap) {
        size_t cap;
        if (jobq_cap) {
            cap = 2 * jobq_cap;
        } else {
            cap = 256;
        }
        auto *q =
            static_cast<port::TaskJob *>(malloc(cap * sizeof(port::TaskJob)));

        if (!q) {
            fputs("vtask: out of memory\n", stderr);
            abort();
        }
        for (size_t k = 0; k < jobq_tail - jobq_head; k++)
            q[k] = jobq[(jobq_head + k) & (jobq_cap - 1)];
        jobq_tail -= jobq_head;
        jobq_head = 0;
        free(jobq);
        jobq = q;
        jobq_cap = cap;
    }
    jobq[jobq_tail++ & (jobq_cap - 1)] = VCC_LITERAL(port::TaskJob, fn, arg);
    njobs++;
    dispatch_locked();
    pthread_mutex_unlock(&mu);
}

void task_wait_idle()
{
    pthread_mutex_lock(&mu);
    while (jobq_head != jobq_tail || jobs_running)
        pthread_cond_wait(&idle_jobs, &mu);
    pthread_mutex_unlock(&mu);
}

/* ---------------- blocking ---------------- */

void task_blocking_begin()
{
    if (blocking_depth++ || !counted)
        return;
    pthread_mutex_lock(&mu);
    running--;
    blocked++;
    blocking_released = true;
    dispatch_locked();
    pthread_mutex_unlock(&mu);
}

void task_blocking_end()
{
    if (--blocking_depth || !blocking_released)
        return;
    blocking_released = false;
    pthread_mutex_lock(&mu);
    running++;
    blocked--;
    pthread_mutex_unlock(&mu);
}

/* ---------------- the calling thread, counters ---------------- */

int task_worker_index()
{
    if (self) {
        return self->index;
    } else {
        return -1;
    }
}

port::TaskStats task_stats_get()
{
    port::TaskStats s;

    pthread_mutex_lock(&mu);
    s.threads = nthreads;
    s.running = running;
    s.blocked = blocked;
    s.idle = nidle;
    s.wakes = nwakes;
    s.jobs = njobs;
    pthread_mutex_unlock(&mu);
    return s;
}

} // namespace port
