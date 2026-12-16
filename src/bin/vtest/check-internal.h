/* What the check runner (check.cpp) shares with the way it runs cases that need a process of their own
   (check-forked-posix.cpp: a child each; check-forked-windows.cpp: one after another here). */
#ifndef VTEST_CHECK_INTERNAL_H
#define VTEST_CHECK_INTERNAL_H
#include <atomic>
#include "check.h"

namespace vtest_suite
{

struct Verdict {
    char *why = nullptr;
};

struct Pool {
    CheckCases *cases = nullptr;
    Array<int> picked;
    Array<Verdict> verdicts;
    bool first = false;   /* -x */
    bool isolate = false; /* --isolate: one forked child per case */
    const char *journal_dir =
        nullptr; /* where worker-W.log is written on failure */
    std::atomic<bool> stop{
        false}; /* -x: a case failed, the rest are not judged */
};

/* the whole contents of a file, NUL-terminated */
char *bytes_of(int fd, size_t *length);

/* judge every picked case, `width` at a time, each in a process of its own where the host has them */
void run_forked(Pool *pool, int width);

} // namespace vtest_suite
#endif
