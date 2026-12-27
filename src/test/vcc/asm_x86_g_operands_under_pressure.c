/* vcc-requires: cpu=x86_64 */
/* More "g" inputs than there are registers: past the registers they are
   memory, as clang does (FFmpeg's gmc_ssse3 has nine beside five pointers
   and counters); one is an expression with no address, kept in a slot. */
__attribute__((noinline)) long run(long a, long b, long c, long d, long e,
                                   int s)
{
    __asm__ volatile("add %5, %0\n\t add %6, %1\n\t add %7, %2\n\t"
                     "add %8, %3\n\t add %9, %4\n\t add %10, %0\n\t"
                     "add %11, %1\n\t add %12, %2\n\t add %13, %3\n\t"
                     "add %14, %4\n\t add %15, %0\n\t add %16, %1\n\t"
                     "add %17, %2\n\t add %18, %3\n\t"
                     : "+r"(a), "+r"(b), "+r"(c), "+r"(d), "+r"(e)
                     : "g"((long)s), "g"((long)s + 1), "g"((long)s + 2),
                       "g"((long)s + 3), "g"((long)s + 4), "g"(1L << s),
                       "g"((long)s * 3), "g"((long)s * 5), "g"((long)s * 7),
                       "g"((long)s * 11), "g"((long)s * 13), "g"((long)s * 17),
                       "g"((long)s * 19), "g"((long)s * 23)
                     : "%rcx", "%rdx", "memory", "cc");
    return a + 2 * b + 3 * c + 4 * d + 5 * e;
}

int main(void)
{
    long s = 3, a = 1, b = 2, c = 3, d = 4, e = 5;
    a += s + (1L << s) + s * 13;
    b += (s + 1) + s * 3 + s * 17;
    c += (s + 2) + s * 5 + s * 19;
    d += (s + 3) + s * 7 + s * 23;
    e += (s + 4) + s * 11;
    return run(1, 2, 3, 4, 5, 3) != a + 2 * b + 3 * c + 4 * d + 5 * e;
}
