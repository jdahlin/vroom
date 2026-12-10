/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: a catch clause; clang names its LSDA and personality reference (GCC_except_table1, DW.ref.__gxx_personality_v0) with symbols vcc does not emit */
// setjmp called inside a try block with an object to destroy is an invoke, not a call: it still
// returns twice, so values live across it (not changed between the two returns, C 7.13.2.1)
// keep spill slots of their own and are right after the second return, while the calls between
// the returns fill their registers and slots with other values.
#include <setjmp.h>
#include <stdio.h>

static jmp_buf env;

struct Guard {
    int id;
    explicit Guard(int i) : id(i) {}
    ~Guard() { id = 0; }
};

__attribute__((noinline)) static long value(long x) { return x * 3 + 1; }
__attribute__((noinline)) static void jump(int code) { longjmp(env, code); }

static long run(long seed)
{
    long kept = value(seed), other = value(kept), third = value(other);
    volatile long result = 0;
    try {
        Guard g(1);
        int r = setjmp(env); /* (an invoke: g is destroyed if it unwinds) */
        if (r == 0) {
            long a = value(kept), b = value(a), c = value(b), d = value(c);
            result = a + b + c + d;
            jump(2);
        }
        result = kept * 1000000 + other * 1000 + third + r;
    } catch (int) {
        return -1;
    }
    return result;
}

int main()
{
    long got = run(5);
    /* kept 16, other 49, third 148, r 2 */
    printf("%ld\n", got);
    return got != 16 * 1000000 + 49 * 1000 + 148 + 2;
}
