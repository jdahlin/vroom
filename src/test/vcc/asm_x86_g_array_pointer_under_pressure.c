/* vcc-requires: cpu=x86_64 */
/* A "g" input kept out of a register past the registers is the value, not
   the object: an array's decay is the array's address, not its first word. */
volatile long v[8] = {1, 2, 3, 4, 5, 6, 7, 8};

__attribute__((noinline)) long run(long a, long b, long c, long d, long e)
{
    long table[2] = {7, 9}, out, sum = 0;
    long p = v[0], q = v[1], r = v[2], s = v[3], t = v[4], u = v[5], w = v[6];

    __asm__ volatile("mov %12, %0\n\t add %6, %1\n\t add %7, %2\n\t"
                     "add %8, %3\n\t add %9, %4\n\t add %10, %5\n\t"
                     : "=&r"(out), "+r"(a), "+r"(b), "+r"(c), "+r"(d), "+r"(e)
                     : "g"(p), "g"(q), "g"(r), "g"(s), "g"(t), "g"(u),
                       "g"(table), "g"(w)
                     : "memory", "cc");
    sum = (out == (long)table) + 2 * (a == 2 && b == 4 && c == 6 && d == 8 &&
                                       e == 10);
    return sum;
}

int main(void)
{
    /* %12 is table (operands: 6 outputs, then p q r s t u = 6..11, table = 12) */
    return run(1, 2, 3, 4, 5) != 3;
}
