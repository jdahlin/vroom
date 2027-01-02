/* Whether bit k is set, k not a constant: of 32 and 64 bits, by a branch, a choice and as a value, set and clear, with
 * counts beyond the width masked, and beside a use of the bit in its place. */
#define NOINLINE __attribute__((noinline))
static int hits;
NOINLINE static void hit(void) { hits++; }

NOINLINE static void in_words(const unsigned long long *w, unsigned k) { if (w[k >> 6] & 1ull << (k & 63)) hit(); }
NOINLINE static void clear(unsigned m, int k) { if (!(m & 1u << k)) hit(); }
NOINLINE static int value(unsigned m, int k) { return (m & 1u << (k & 31)) != 0; }
NOINLINE static int is_clear(unsigned long long m, int k) { return (m & 1ull << k) == 0; }
NOINLINE static int pick(unsigned m, int k, int a, int b) { return 1u << k & m ? a : b; }
NOINLINE static unsigned place(unsigned m, int k) { return m & 1u << k; }
NOINLINE static unsigned flip_if_set(unsigned m, int k) { unsigned bit = 1u << k; return m & bit ? m ^ bit : m | 1; }
NOINLINE static unsigned long long byte_count(unsigned long long x, unsigned char k) { return x >> (k & 63); }

int main(void)
{
    static const unsigned long long words[] = {0x8000000000000001ull, 0x0000000180000000ull};
    for (unsigned k = 0; k < 128; k++) {
        int want = k == 0 || k == 63 || k == 64 + 31 || k == 64 + 32;
        hits = 0;
        in_words(words, k);
        if (hits != want)
            return 1;
        if (is_clear(words[k / 64], k % 64) != !want)
            return 2;
    }
    const unsigned m = 0x80000005u;
    for (int k = 0; k < 32; k++) {
        int want = k == 0 || k == 2 || k == 31;
        hits = 0;
        clear(m, k);
        if (hits == want || value(m, k) != want || value(m, k + 32) != want || pick(m, k, 7, 9) != (want ? 7 : 9))
            return 3;
        if (place(m, k) != (want ? 1u << k : 0) || flip_if_set(m, k) != (want ? m - (1u << k) : m))
            return 4;
    }
    return byte_count(words[0], 63) != 1 || byte_count(words[0], 64) != words[0] || byte_count(words[0], 255) != 1;
}
