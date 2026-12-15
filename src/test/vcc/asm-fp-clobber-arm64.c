/* vcc-requires: cpu=aarch64 */
/* An asm that writes x29 in a function without a call: with lr too, next to an atomic, with a
 * large frame, as asm goto (found by vtest suite asm-random: a crash at -O0, errors above). */
typedef unsigned long u64;

__attribute__((noinline)) static u64 both(u64 v)
{
    register u64 out __asm__("x29");
    register u64 in __asm__("x30") = v;

    __asm__("add %0, %1, #1" : "=r"(out) : "r"(in) : "x8");
    return out;
}

__attribute__((noinline)) static u64 atomic(u64 *p, u64 v)
{
    register u64 out __asm__("x29");

    __asm__("add %0, %1, #2" : "=&r"(out) : "r"(v));
    v = out;
    return v + __atomic_fetch_xor(p, v, __ATOMIC_SEQ_CST);
}

__attribute__((noinline)) static u64 large(u64 v)
{
    volatile u64 a[200];

    a[v] = v;
    __asm__ volatile("mov x29, #0" ::: "x29");
    return a[v] + 3;
}

__attribute__((noinline)) static u64 jump(u64 v)
{
    register u64 out __asm__("x29");

    __asm__ goto("add %0, %1, #4\n\ttbnz %0, #0, %l2" : "=&r"(out) : "r"(v) : : odd);
    v = out;
    return v;
odd:
    v = out;
    return v + 100;
}

__attribute__((noinline)) static u64 jump_only(u64 v)
{
    __asm__ goto("mov x29, #0\n\ttbnz %0, #0, %l1" : : "r"(v) : "x29" : odd);
    return 1;
odd:
    return 2;
}

int main(void)
{
    u64 word = 1;

    if (both(5) != 6)
        return 1;
    if (atomic(&word, 5) != 8 || word != 6)
        return 2;
    if (large(7) != 10)
        return 3;
    if (jump(4) != 8 || jump(5) != 109)
        return 4;
    if (jump_only(4) != 1 || jump_only(5) != 2)
        return 5;
    return 0;
}
