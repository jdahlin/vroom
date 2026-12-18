/* vcc-requires: cpu=x86_64 */
/* Seven "m" operands that are locals beside six registers: each used to take
   a register for its address (FFmpeg's CABAC asm ran out); a local is now
   addressed from the frame, from rsp when the function has no frame pointer. */
__attribute__((noinline)) int sum(int a, int b, int c, int d, int e, int g)
{
    int m1 = 1, m2 = 2, m3 = 3, m4 = 4, m5 = 5, m6 = 6, m7 = 7;

    __asm__ volatile("add %6, %0\n\t add %7, %1\n\t add %8, %2\n\t"
                     "add %9, %3\n\t add %10, %4\n\t add %11, %5\n\t"
                     "add %12, %0\n\t"
                     : "+r"(a), "+r"(b), "+r"(c), "+r"(d), "+r"(e), "+r"(g)
                     : "m"(m1), "m"(m2), "m"(m3), "m"(m4), "m"(m5), "m"(m6),
                       "m"(m7)
                     : "memory", "cc");
    return a + b * 2 + c * 3 + d * 4 + e * 5 + g * 6;
}

int main(void)
{
    return sum(10, 20, 30, 40, 50, 60) != 1008;
}
