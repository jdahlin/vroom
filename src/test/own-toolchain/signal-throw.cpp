//% flags -D_GNU_SOURCE
/* An exception and a backtrace out of a signal handler, on the thread's stack and on another. */
#include <initializer_list>
#include <signal.h>
#include <stdint.h>
#include <unwind.h>

static int destroyed, interrupted;
struct Counted {
    ~Counted() { destroyed++; }
};

static _Unwind_Reason_Code frame(_Unwind_Context *context, void *found)
{
    int before = 0;
    (void)_Unwind_GetIPInfo(context, &before);
    interrupted += before;
    if (_Unwind_GetRegionStart(context) == *static_cast<uintptr_t *>(found))
        *static_cast<uintptr_t *>(found) = 0;
    return _URC_NO_REASON;
}

static uintptr_t looked_for;

static void handler(int number)
{
    Counted here;
    _Unwind_Backtrace(frame, &looked_for);
    throw number;
}

/* (glibc declares raise as throwing nothing) */
static int (*volatile send)(int) = raise;

__attribute__((noinline)) static int raised(int number)
{
    Counted here;
    try {
        send(number);
    } catch (int got) {
        return got;
    }
    return 0;
}

int main()
{
    alignas(16) static char other[65536];
    stack_t stack = {};
    stack.ss_sp = other;
    stack.ss_size = sizeof other;
    if (sigaltstack(&stack, nullptr))
        return 1;
    for (int flags : {SA_NODEFER, SA_NODEFER | SA_ONSTACK}) {
        struct sigaction action = {};
        action.sa_handler = handler;
        action.sa_flags = flags;
        sigaction(SIGUSR1, &action, nullptr);
        destroyed = interrupted = 0;
        looked_for = reinterpret_cast<uintptr_t>(raised);
        if (raised(SIGUSR1) != SIGUSR1 || destroyed != 2)
            return 2;
        if (looked_for || interrupted != 1)
            return 3;
    }
    return 0;
}
