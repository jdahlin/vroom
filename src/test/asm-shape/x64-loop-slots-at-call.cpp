/* A loop that calls first and reads more pointers than a call keeps registers for: those that do
 * not fit enter it in their slots.
 *
 * Why: the header took them in registers that its first call overwrites, so the back edge loaded
 * all of them again each round, for nothing (vir/register-allocation.cpp: alloc_loop_call_leave).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * the value is loaded where it is an argument
 * TEXT: walk: movq\t\d*\(%rsp\), %rdi
 * NO-TEXT: walk: movq\t\d+\(%rsp\), %rax
 * NO-TEXT: walk: movq\t\d+\(%rsp\), %rcx
 */
extern "C" {
void step(int *);
void walk(int *p, const long *n)
{
    int *a = p + n[0], *b = p + n[1], *c = p + n[2], *d = p + n[3],
        *e = p + n[4], *f = p + n[5], *g = p + n[6], *h = p + n[7];
    do {
        step(a);
        step(b);
        step(c);
        step(d);
        step(e);
        step(f);
        step(g);
        step(h);
    } while (*p);
}
}
