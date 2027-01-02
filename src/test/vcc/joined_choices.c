/* a choice under two conditions is one choice, and a sum with a term that is added or not adds the term or 0 */
#define N __attribute__((noinline))
typedef unsigned long long u64;

N unsigned bits_both(unsigned l, unsigned r, unsigned m)
{
    if ((l & 1) && (r & 2))
        m |= 4;
    if ((l & 2) && (r & 4))
        m |= 8;
    return m;
}
N int both(int a, int b, int c, int d, int x, int y) { return a < b ? (c < d ? x : y) : y; }
N int either(int a, int b, int c, int d, int x, int y) { return a < b ? x : (c < d ? x : y); }
N int either_unsigned(unsigned a, unsigned b, u64 c, u64 d, int x, int y) { return a >= b ? x : (c > d ? x : y); }
/* two choices by one joined condition */
N int pair(int a, int b, int c, int d, int *at)
{
    int x = at[0], y = at[1];
    if (a == b && c != d) {
        x = at[2];
        y = at[3] + a;
    }
    return x * 100 + y;
}
/* the smaller of two, and only then */
N int least(int c, int x, int y) { return c > 3 ? (x < y ? x : y) : y; }
N unsigned short set_of(const unsigned char *v)
{
    unsigned short set = 0;
    for (int i = 0; i < 6; i++)
        if (v[i])
            set |= (unsigned short)(1u << v[i]);
    return set;
}
N long difference(long s, const long *v, const int *c)
{
    for (int i = 0; i < 5; i++)
        if (c[i])
            s -= v[i];
    return s;
}
N long flipped(long s, const long *v, const int *c)
{
    for (int i = 0; i < 5; i++)
        if (!c[i])
            s ^= v[i];
    return s;
}

int main(void)
{
    static const unsigned char v[6] = {3, 0, 15, 3, 0, 1};
    static const long w[5] = {1, 20, 300, 4000, -50000};
    static const int c[5] = {1, 0, -1, 0, 7};
    int at[4] = {1, 2, 3, 4};

    for (unsigned l = 0; l < 4; l++)
        for (unsigned r = 0; r < 8; r++) {
            unsigned want = 16 + 4 * ((l & 1) & (r >> 1 & 1)) + 8 * ((l >> 1 & 1) & (r >> 2 & 1));
            if (bits_both(l, r, 16) != want)
                return 1;
        }
    for (int k = 0; k < 4; k++) {
        int p = k & 1, q = k >> 1;
        if (both(0, p, 5, 5 + q, 7, 8) != (k == 3 ? 7 : 8))
            return 2;
        if (either(0, p, -5, -5 + q, 7, 8) != (k ? 7 : 8))
            return 3;
        if (either_unsigned(~0u - 1 + (unsigned)p, ~0u, 1ull << 40 | (unsigned)q, 1ull << 40, 7, 8) != (k ? 7 : 8))
            return 4;
        if (pair(9, 9 + p, 1, 1 + q, at) != (k == 2 ? 313 : 102))
            return 5;
    }
    if (least(4, 1, 2) != 1 || least(4, 2, 1) != 1 || least(3, 1, 2) != 2 || least(4, -1, 1) != -1)
        return 6;
    if (set_of(v) != ((1 << 3) | (1 << 15) | (1 << 1)))
        return 7;
    if (difference(10, w, c) != 10 - 1 - 300 + 50000 || flipped(10, w, c) != (10 ^ 20 ^ 4000))
        return 8;
    return 0;
}
