/* A multi-output asm whose results live across a call: the allocator moved the first
 * projection to a callee-saved register that held a later output of the same asm. */
#include <stdint.h>

#if defined(__x86_64__)

__attribute__((noinline)) static void touch(unsigned *p) { *p += 1; }

__attribute__((noinline)) static unsigned f(const unsigned char *in, unsigned char *probs, unsigned range,
                                            unsigned code, int n)
{
    unsigned symbol = 1, sum = 0;
    const unsigned char *ptr = in;

    for (int i = 0; i < n; i++) {
        unsigned t0, t1, p0, p1;

        __asm__("mov %[range], %[t0]\n\t"
                "mov %[code], %[t1]\n\t"
                "movzbl (%[probs]), %k[p0]\n\t"
                "lea 1(%q[t0],%q[t1]), %q[p1]\n\t"
                "add %k[p0], %k[range]\n\t"
                "xor %k[p1], %k[code]\n\t"
                "lea (%q[p0],%q[p1]), %q[symbol]\n\t"
                "inc %[ptr]\n\t"
                : [range] "+&r"(range), [code] "+&r"(code), [t0] "=&r"(t0), [t1] "=&r"(t1), [p0] "=&r"(p0),
                  [p1] "=&r"(p1), [symbol] "=&r"(symbol), [ptr] "+&r"(ptr)
                : [probs] "r"(probs)
                : "cc", "memory");
        touch(&sum);
        sum += symbol + range + code + *ptr;
    }
    return sum + (unsigned)(ptr - in);
}

int main(void)
{
    unsigned char in[64], probs[2] = {3, 5};
    unsigned expect = 0, got;

    for (int i = 0; i < 64; i++)
        in[i] = (unsigned char)(i * 7);
    got = f(in, probs, 100, 200, 5);
    /* computed by hand with the same recurrence */
    {
        unsigned range = 100, code = 200, sum = 0, symbol = 1;
        const unsigned char *ptr = in;

        for (int i = 0; i < 5; i++) {
            unsigned p0 = probs[0], p1 = range + code + 1;
            range += p0;
            code ^= p1;
            symbol = p0 + p1;
            ptr++;
            sum += 1;
            sum += symbol + range + code + *ptr;
        }
        expect = sum + (unsigned)(ptr - in);
    }
    return got == expect ? 0 : 1;
}
#else
int main(void)
{
    return 0; /* x86-64 inline assembly */
}
#endif
