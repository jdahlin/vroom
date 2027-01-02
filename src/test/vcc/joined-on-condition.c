/* Sums, differences, or and xor that a loop goes on with on a condition, on either way, of 16, 32 and 64 bits, against the same
 * loop with a branch that stays (an asm statement in it). */
#define NOINLINE __attribute__((noinline))
#define BOTH(name, type, start, body)                                                                                  \
    NOINLINE static type name(const int *p, int n)                                                                     \
    {                                                                                                                  \
        type s = start;                                                                                                \
        for (int i = 0; i < n; i++) {                                                                                  \
            int v = p[i];                                                                                              \
            body;                                                                                                      \
        }                                                                                                              \
        return s;                                                                                                      \
    }                                                                                                                  \
    NOINLINE static type name##_branches(const int *p, int n)                                                          \
    {                                                                                                                  \
        type s = start;                                                                                                \
        for (int i = 0; i < n; i++) {                                                                                  \
            int v = p[i];                                                                                              \
            __asm__ volatile("" : "+r"(v));                                                                            \
            body;                                                                                                      \
            __asm__ volatile("");                                                                                      \
        }                                                                                                              \
        return s;                                                                                                      \
    }
BOTH(set, unsigned short, 0, if (v) s |= (unsigned short)(1u << (v & 15)))
BOTH(evens, unsigned, 7, if (!(v & 1)) s += v)
BOTH(less, unsigned, 7, if (v & 2) s -= v; else s -= 0)
BOTH(turned, unsigned long long, 1, if (v > 3) s ^= (unsigned long long)v << 33)
BOTH(either, unsigned, 1, if (v & 4) s += v; else s ^= v)
BOTH(from_zero, int, 0, if (v & 8) s = v - s)
BOTH(twice, unsigned, 1, if (v & 1) s += s)
BOTH(flags, unsigned char, 0, if ((v & 1) && (v & 6)) s |= 4; if ((v & 2) && (v & 9)) s |= 8; if ((v & 1) && (v & 2)) s ^= 9)
BOTH(smallest, int, 99, if (v < s) s = v)
BOTH(modular, unsigned, 3, if (v & 1) { unsigned left = 1000u - s; s = (unsigned)v >= left ? v - left : s + v; })
BOTH(stepped, unsigned, 0, if (v & 2) s += 5; if (v & 4) s -= 1)
BOTH(counted, int, 0, if (v > 100) s++)

int main(void)
{
    int p[67];
    unsigned x = 5;
    for (int i = 0; i < 67; i++)
        p[i] = (x = x * 1103515245 + 12345) >> 16 & (i % 3 ? 0xff : 3);
    for (int n = 0; n <= 67; n++) {
#define SAME(name)                                                                                                     \
    if (name(p, n) != name##_branches(p, n))                                                                           \
        return 1;
        SAME(set) SAME(evens) SAME(less) SAME(turned) SAME(either) SAME(from_zero) SAME(twice) SAME(counted)
        SAME(flags) SAME(smallest) SAME(modular) SAME(stepped)
    }
    return 0;
}
