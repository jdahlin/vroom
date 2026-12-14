/* vtest: ok 0 */
/* A backtrace taken in a signal handler crosses the kernel's signal frame (the
 * C library's trampoline, whose call frame information uses expressions) and
 * reaches the function that was interrupted. */
#include <signal.h>
#include <unwind.h>

struct seen {
    int count;
    void *start[24];
};

static struct seen seen;

static _Unwind_Reason_Code visit(struct _Unwind_Context *c, void *p)
{
    struct seen *s = p;

    if (s->count < 24)
        s->start[s->count] = _Unwind_FindEnclosingFunction((void *)_Unwind_GetIP(c));
    s->count++;
    return _URC_NO_REASON;
}

static void handler(int sig)
{
    (void)sig;
    _Unwind_Backtrace(visit, &seen);
}

static volatile int sink;

__attribute__((noinline)) static void interrupted(void)
{
    int r = raise(SIGUSR1);

    sink = r; /* (no tail call: this function keeps its frame) */
}

int main(void)
{
    int found_interrupted = 0, found_main = 0;
    struct sigaction sa = {0};

    sa.sa_handler = handler;
    sigaction(SIGUSR1, &sa, 0);
    interrupted();
    for (int i = 0; i < seen.count && i < 24; i++) {
        found_interrupted |= seen.start[i] == (void *)interrupted;
        found_main |= seen.start[i] == (void *)main;
    }
    if (seen.count >= 5 && found_interrupted && found_main)
        return 0;
    return 1;
}
