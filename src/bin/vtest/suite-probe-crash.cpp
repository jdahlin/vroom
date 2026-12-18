/*
 * The probe-crash suite: cases judged in this process (not forked), two of them in flight on two threads when one
 * faults, a third queued behind them (child of s1-acceptance; `vtest` leaves it out).  Run with -j 2 and --record: the
 * faulting case is CRASH, its peer in flight ERROR with the same incident, the queued case NOT-RUN, the run ends incomplete.
 */
#include "check.h"
#include "collector.h"
#include <atomic>
#include <signal.h>
#include <time.h>

namespace vtest_suite
{

namespace
{

std::atomic<int> started{0};

void wait_for(int count)
{
    for (int i = 0; i < 5000 && started.load() < count; i++) {
        timespec ms = {.tv_sec = 0, .tv_nsec = 1000000};
        nanosleep(&ms, nullptr);
    }
}

char *judge(void *, const Instance &instance)
{
    int index = instance.index;
    if (index == 0) { /* in flight until the crash */
        started.fetch_add(1);
        for (int i = 0; i < 5000; i++) {
            timespec ms = {.tv_sec = 0, .tv_nsec = 1000000};
            nanosleep(&ms, nullptr);
        }
    }
    if (index == 1) {
        wait_for(1);
        raise(SIGSEGV);
    }
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    collector.test("in-flight");
    collector.test("faults");
    collector.test("queued");
    return collector_run("probe-crash", collector, judge, nullptr, o, false);
}

Suite crash_suite = {
    .name = "probe-crash",
    .about =
        "child of s1-acceptance: a fault in a suite judged in this process",
    .run = run_suite,
    .probe = true};
SuiteRegistration crash_registration(&crash_suite);

} // namespace

} // namespace vtest_suite
