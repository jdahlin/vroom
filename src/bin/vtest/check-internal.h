/* What the check runner (check.cpp) shares with the way it runs cases that need a process of their own
   (check-forked-posix.cpp: a child each; check-forked-windows.cpp: one after another here). */
#ifndef VTEST_CHECK_INTERNAL_H
#define VTEST_CHECK_INTERNAL_H
#include <array>
#include <atomic>
#include "check.h"
#include "run-record.h"

namespace vtest_suite
{

struct Verdict {
    char *why = nullptr;
    char *evidence =
        nullptr; /* JSON members of a fault: signal, address, frames (null: none) */
    int worker =
        -1; /* the forked worker that took the case (-1: none or unknown) */
    const char *outcome =
        nullptr; /* CRASH or ERROR: the process died or never ran the case; else FAIL */
    bool recorded =
        false; /* its result is in the archive already (written when it ended, not at the end of the run) */
    double milliseconds = 0; /* --durations: how long the judge took */
    bool judged =
        false; /* the case ran to a verdict, pass or fail (else it is NOT-RUN) */
};

struct Pool {
    CheckCases *cases = nullptr;
    common::vector<int> picked;
    common::vector<Verdict> verdicts;
    /* the archive while the cases run in this process (not forked): each verdict is committed as it is made, and the
       cases in flight are listed so that a fatal signal can attribute them */
    RunRecord *live = nullptr;
    std::atomic_flag live_lock = ATOMIC_FLAG_INIT;
    std::array<std::atomic<int>, 128> active = {};
    std::atomic<int> threads{0};
    std::atomic<int> next{0}; /* the slot the next free thread judges */
    int *started_by =
        nullptr; /* shared memory, one int per slot: the worker that took it, -1 before */
    int deadline_override = -1;
    /* Slots follow selection, replay and shuffling. Markers follow the original test. */
    int deadline_milliseconds(int slot) const
    {
        if (deadline_override >= 0)
            return deadline_override;
        if (!cases->timeouts.empty()) {
            int marked = cases->timeouts[picked[slot]];
            if (marked > 0)
                return marked;
        }
        return 120000;
    }
    bool first = false; /* -x or --maxfail: stop after max_failures failures */
    int max_failures = 0;
    std::atomic<int> failures{0};
    bool isolate = false; /* --isolate: one forked child per case */
    const char *journal_dir =
        nullptr; /* where worker-W.log is written on failure */
    std::atomic<bool> stop{
        false}; /* -x: a case failed, the rest are not judged */
};

/* a verdict text that counts as a failure (an UNSUPPORTED marker is a skip); null: a pass */
bool verdict_is_failure(const char *why);
/* one more failure: true when --maxfail is reached (stop judging) */
bool pool_failure_reached(Pool *pool);

/* the whole contents of a file, NUL-terminated */
char *bytes_of(int fd, size_t *length);

/* judge every picked case, `width` at a time, each in a process of its own where the host has them */
void run_forked(Pool *pool, int width);

} // namespace vtest_suite
#endif
