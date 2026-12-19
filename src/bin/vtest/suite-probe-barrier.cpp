/*
 * The probe-barrier suite: two cases held at a barrier until both have started, one of which then faults, and a
 * third case queued behind them (child of s1-acceptance; `vtest` leaves it out).  Run with -j 2: the faulting
 * worker's case is CRASH, its held peer is still judged (PASS) in its own process, the queued case runs on a fresh worker.
 */
#include "check.h"
#include "collector.h"
#include <atomic>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

namespace vtest_suite
{

namespace
{

std::atomic<int> *arrived = nullptr; /* shared between the forked workers */

/* wait until both held cases have started (five seconds at most: a single job would wait for ever) */
/* false when the other case never arrived */
bool hold()
{
    arrived->fetch_add(1);
    for (int i = 0; i < 5000 && arrived->load() < 2; i++) {
        timespec ms = {.tv_sec = 0, .tv_nsec = 1000000};
        nanosleep(&ms, nullptr);
    }
    return arrived->load() >= 2;
}

char *judge(void *, const Instance &instance)
{
    int index = instance.index;
    if (index == 0 && !hold())
        return text_dup("the other held case never arrived");
    if (index == 1) {
        if (!hold())
            return text_dup("the other held case never arrived");
        raise(SIGSEGV);
    }
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    void *mem = mmap(nullptr, sizeof(std::atomic<int>), PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED)
        return 2;
    arrived = new (mem) std::atomic<int>(0);
    Collector collector;
    collector.test("held-pass");
    collector.test("held-segv");
    collector.test("queued-pass");
    return collector_run("probe-barrier", collector, judge, nullptr, o, true);
}

Suite barrier_suite = {
    .name = "probe-barrier",
    .about = "child of s1-acceptance: two held cases, one faults, one queued",
    .run = run_suite,
    .probe = true};
SuiteRegistration barrier_registration(&barrier_suite);

} // namespace

} // namespace vtest_suite
