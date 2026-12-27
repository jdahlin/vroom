/* vcc-requires: cpu=x86_64 */
/* Eleven operands in registers with rcx clobbered: all of rax, rdx, rsi, rdi,
   r8, r9, rbx, r12-r15 (FFmpeg's decode_significance_8x8 asks for as many;
   r12, the base of a realigned frame, is the last one an operand is given). */
__attribute__((noinline)) long run(long a, long b, long c, long d, long e,
                                   long g, long h, long i, long j, long k)
{
    long x;

    __asm__ volatile("mov %7, %0\n\t add %8, %0\n\t add %9, %0\n\t add %10, %0\n\t"
                     "add %0, %1\n\t add %0, %2\n\t add %0, %3\n\t"
                     "add %0, %4\n\t add %0, %5\n\t add %0, %6\n\t"
                     : "=&q"(x), "+r"(a), "+r"(b), "+&r"(c), "+&r"(d),
                       "+&r"(e), "+r"(g)
                     : "r"(h), "r"(i), "r"(j), "r"(k)
                     : "%rcx", "memory", "cc");
    return x * 1000000 + a + b + c + d + e + g;
}

int main(void)
{
    /* x = 8 + 9 + 10 + 11 = 38; each of a..g gets 38 added */
    long expected = 38 * 1000000 + (1 + 38) + (2 + 38) + (3 + 38) + (4 + 38) +
                    (5 + 38) + (6 + 38);

    return run(1, 2, 3, 4, 5, 6, 8, 9, 10, 11) != expected;
}
