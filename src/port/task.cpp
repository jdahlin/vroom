/*
 * The thread pool and the CPU budget behind task.h.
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
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "common/literal.h"
#include "port/sync.h"
#include <atomic>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "port/task.h"
#include "port/clock.h"
#include <host/cpus.h>
#include <host/stack.h>
#include "common/fail.h"

constexpr auto VTASK_MAX_THREADS = 512;

namespace port
{

struct TaskLoop {
    port::TaskItemFn *fn{};
    void *arg{};
    size_t n{};
    std::atomic<size_t> next;
    /* items taken per claim of next: 1, or for VTASK_SMALL_ITEMS about
       VTASK_CLAIM_NS of them (one atomic add per item was 42% of linking
       V8's mksnapshot, its threads contending for the index) */
    size_t chunk{};
    int want{};               /* helpers still wanted (under mu) */
    int active{};             /* helpers assigned and not done (under mu) */
    port::Cond done{};        /* active reached 0 */
    common::JobContext job{}; /* the caller's, exit null outside a job */
    std::atomic<bool> failed; /* an item left through the job's exit */
    std::atomic<bool> internal_error; /* ... in a VBUG */
    port::TaskLoop *next_open{};      /* in open_loops while want > 0 */
};

struct TaskThread {
    port::Cond wake;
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

static port::Mutex mu = PORT_MUTEX_INIT;
static port::Cond idle_jobs = PORT_COND_INIT; /* no job queued or running */
static port::TaskLoop *open_loops;
static port::TaskThread *idle_top;
static std::array<port::TaskThread *, VTASK_MAX_THREADS> threads;
static int nthreads, budget, running, blocked, nidle, jobs_running;
static unsigned long nwakes, njobs;
static port::TaskJob *jobq;
static size_t jobq_head, jobq_tail, jobq_cap; /* ring, cap a power of two */
static size_t stack_size;
static bool stack_fixed;

static thread_local port::TaskThread *self;
static thread_local int counted; /* this thread is in running */
static thread_local int blocking_depth;
static thread_local bool
    blocking_released; /* the outermost region gave the slot back */

/* ---------------- the machine ---------------- */

static port::TaskCpus cpus_probe()
{
    return host::cpus_probe();
}

static port::TaskCpus cpus;
static port::Once cpus_once = PORT_ONCE_INIT;

static void cpus_init()
{
    cpus = cpus_probe();
}

port::TaskCpus task_cpus_probe()
{
    port::once(&cpus_once, cpus_init);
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
    port::mutex_lock(&mu);
    int b = budget_locked();
    port::mutex_unlock(&mu);
    return b;
}

static void dispatch_locked();

void task_budget_set(int n)
{
    port::mutex_lock(&mu);
    budget = n > 0 ? n : port::task_cpus_probe().granted;
    dispatch_locked();
    port::mutex_unlock(&mu);
}

int task_jobs_from_environment(int fallback)
{
    const char *s = getenv("VCC_JOBS");
    char *end = nullptr;
    long n = 0;

    if (!s || !*s)
        return fallback;
    n = strtol(s, &end, 10);
    if (*end || n <= 0 || n > 4096) {
        return fallback;
    }
    return static_cast<int>(n);
}

/* the main thread's stack: its rlimit (8 MB by default), at least 1 MB */
static size_t main_stack_size()
{
    return host::main_stack_size();
}

/* ---------------- threads ---------------- */

static void *thread_main(void *arg);

/* a new pool thread, asleep with nothing assigned; NULL at the cap or if
   the system refuses (under mu) */
static port::TaskThread *thread_create_locked()
{
    port::TaskThread *t = nullptr;
    port::Thread th{};

    if (nthreads >= VTASK_MAX_THREADS ||
        !(t = static_cast<port::TaskThread *>(calloc(1, sizeof(*t)))))
        return nullptr;
    if (!stack_fixed) {
        stack_fixed = true;
        if (!stack_size)
            stack_size = main_stack_size();
    }
    port::cond_init(&t->wake);
    t->index = nthreads;
    if (!port::thread_start(&th, stack_size, true, thread_main, t)) {
        port::cond_destroy(&t->wake);
        free(t);
        return nullptr;
    }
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
        port::cond_signal(&t->wake);
    }
}

static void loop_items_run(void *arg)
{
    auto *l = static_cast<port::TaskLoop *>(arg);
    size_t i = 0;

    while ((i = std::atomic_fetch_add_explicit(
                &l->next, l->chunk, std::memory_order_relaxed)) < l->n) {
        size_t end = l->n;
        if (l->chunk < end - i)
            end = i + l->chunk;
        for (; i < end; i++)
            l->fn(l->arg, i);
    }
}

/* the items as a part of the caller's job: a failure ends the loop, not the
   thread, and task_parallel_for fails when every thread is out of it */
static void loop_run(port::TaskLoop *l)
{
    if (!l->job.exit) {
        loop_items_run(l);
        return;
    }
    const common::JobContext own = common::job_context_get();
    const int depth = blocking_depth;

    common::job_context_set(l->job);
    if (!common::job_try(loop_items_run, l)) {
        while (blocking_depth > depth)
            port::task_blocking_end();
        if (common::job_internal_error)
            std::atomic_store(&l->internal_error, true);
        common::job_internal_error = false;
        std::atomic_store(&l->failed, true);
        std::atomic_store(&l->next, l->n);
    }
    common::job_context_set(own);
}

static void *thread_main(void *arg)
{
    auto *t = static_cast<port::TaskThread *>(arg);

    self = t;
    port::mutex_lock(&mu);
    for (;;) {
        port::TaskLoop *l = nullptr;
        port::TaskFn *fn = nullptr;
        void *fa = nullptr;

        while (!t->assigned)
            port::cond_wait(&t->wake, &mu);
        l = t->loop;
        fn = t->job_fn;
        fa = t->job_arg;
        t->loop = nullptr;
        t->job_fn = nullptr;
        t->assigned = false;
        port::mutex_unlock(&mu);
        counted = 1;
        if (l)
            loop_run(l);
        else
            fn(fa);
        counted = 0;
        port::mutex_lock(&mu);
        if (l) {
            if (--l->active == 0)
                port::cond_signal(&l->done);
        } else if (--jobs_running == 0 && jobq_head == jobq_tail) {
            port::cond_broadcast(&idle_jobs);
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
    return static_cast<uint64_t>(port::clock_seconds() * 1e9);
}

/* VTASK_SMALL_ITEMS: waking a thread costs about as much as 50 us of work */
static constexpr uint64_t VTASK_PROBE_NS = 30000;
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
    int helpers = 0;
    bool outside = false;

    if (n == 0)
        return;
    if (width <= 0)
        width = port::task_budget();
    if (width <= 1 || n == 1) {
        for (; i < n; i++)
            fn(arg, i);
        return;
    }
    if (flags & port::VtaskSmallItems) {
        uint64_t t0 = clock_ns(), el = 0, left = 0, w = 0;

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
        common::keep_min(chunk, most);
        chunk = std::max<size_t>(chunk, 1);
    }
    l.fn = fn;
    l.arg = arg;
    l.n = n;
    l.chunk = chunk;
    std::atomic_store_explicit(&l.next, i, std::memory_order_relaxed);
    l.want = helpers;
    l.active = 0;
    l.job = common::job_context_get();
    std::atomic_store_explicit(&l.failed, false, std::memory_order_relaxed);
    std::atomic_store_explicit(&l.internal_error, false,
                               std::memory_order_relaxed);
    port::cond_init(&l.done);
    port::mutex_lock(&mu);
    outside = !counted;
    if (outside) {
        running++;
        counted = 1;
    }
    l.next_open = open_loops;
    open_loops = &l;
    dispatch_locked();
    port::mutex_unlock(&mu);

    loop_run(&l);

    port::mutex_lock(&mu);
    if (l.want > 0) { /* helpers that never came: not waited for */
        port::TaskLoop **p = &open_loops;

        while (*p != &l)
            p = &(*p)->next_open;
        *p = l.next_open;
        l.want = 0;
    }
    while (l.active)
        port::cond_wait(&l.done, &mu);
    if (outside) {
        running--;
        counted = 0;
        dispatch_locked();
    }
    port::mutex_unlock(&mu);
    port::cond_destroy(&l.done);
    if (std::atomic_load(&l.failed)) {
        common::job_internal_error = std::atomic_load(&l.internal_error);
        common::job_leave();
    }
}

/* ---------------- jobs ---------------- */

void task_spawn(port::TaskFn *fn, void *arg)
{
    port::mutex_lock(&mu);
    if (jobq_tail - jobq_head == jobq_cap) {
        size_t cap = 0;
        if (jobq_cap) {
            cap = 2 * jobq_cap;
        } else {
            cap = 256;
        }
        auto *q =
            static_cast<port::TaskJob *>(malloc(cap * sizeof(port::TaskJob)));

        if (!q) {
            common::out_of_memory();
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
    port::mutex_unlock(&mu);
}

void task_wait_idle()
{
    port::mutex_lock(&mu);
    while (jobq_head != jobq_tail || jobs_running)
        port::cond_wait(&idle_jobs, &mu);
    port::mutex_unlock(&mu);
}

/* ---------------- blocking ---------------- */

void task_blocking_begin()
{
    if (blocking_depth++ || !counted)
        return;
    port::mutex_lock(&mu);
    running--;
    blocked++;
    blocking_released = true;
    dispatch_locked();
    port::mutex_unlock(&mu);
}

void task_blocking_end()
{
    if (--blocking_depth || !blocking_released)
        return;
    blocking_released = false;
    port::mutex_lock(&mu);
    running++;
    blocked--;
    port::mutex_unlock(&mu);
}

/* ---------------- the calling thread, counters ---------------- */

int task_worker_index()
{
    if (self) {
        return self->index;
    }
    return -1;
}

port::TaskStats task_stats_get()
{
    port::TaskStats s{};

    port::mutex_lock(&mu);
    s.threads = nthreads;
    s.running = running;
    s.blocked = blocked;
    s.idle = nidle;
    s.wakes = nwakes;
    s.jobs = njobs;
    port::mutex_unlock(&mu);
    return s;
}

} // namespace port
