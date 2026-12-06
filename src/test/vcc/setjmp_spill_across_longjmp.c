/* A value live across libc setjmp whose spill slot must not be shared with one of the first return's path: after longjmp it is read from its own slot. */
#include <setjmp.h>
#include <stdio.h>
#define EACH(F) F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) \
    F(12) F(13) F(14) F(15) F(16) F(17) F(18) F(19) F(20) F(21) F(22) F(23)
#define V(i) long v##i = opaque(seed + i);
#define W(i) long w##i = opaque(1000 + i);
#define SUM_W(i) +w##i
#define SUM_V(i) +(i + 1) * v##i
static jmp_buf jb;
__attribute__((noinline)) long opaque(long x) { return x * 3 + 1; }
__attribute__((noinline)) void thrower(long a) { if (a) longjmp(jb, 1); }
__attribute__((noinline)) long test(long seed)
{
    EACH(V)
    if (setjmp(jb) == 0) {
        EACH(W)
        long s = 0 EACH(SUM_W);
        thrower(s);
        return s;
    }
    return 0 EACH(SUM_V); /* v0..v23 are unchanged since setjmp */
}
int main(void) { printf("%ld\n", test(7)); return 0; }
