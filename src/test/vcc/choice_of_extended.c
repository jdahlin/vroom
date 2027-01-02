/* a choice of two words that are extended, or of one and a constant: the extension is of what was chosen */
#define N __attribute__((noinline))
typedef long long s64;
typedef unsigned long long u64;

N s64 both_signed(int c, int x, int y) { return c < 3 ? (s64)x : (s64)y; }
N u64 both_unsigned(int c, unsigned x, unsigned y) { return c < 3 ? (u64)x : (u64)y; }
N s64 mixed(int c, int x, unsigned y) { return c < 3 ? (s64)x : (s64)y; }
N s64 negative_or(int c, int x) { return c < 3 ? -7ll : (s64)(x + 1); }
N u64 ones_or(int c, unsigned x) { return c < 3 ? ~0ull : (u64)(x + 1); }
N u64 word_or(int c, unsigned x) { return c < 3 ? 0xffffffffull : (u64)(x + 1); }
N s64 large_or(int c, int x) { return c < 3 ? 0x80000000ll : (s64)(x + 1); }
N int element(const int *a, int c, int i, int j) { return a[c < 3 ? i : j]; }
/* two compares before two choices */
N int inside(int x, int low, int high)
{
    int below = x < low, above = high < x;
    int r = above ? high : x;
    return below ? low : r;
}

int main(void)
{
    static const int a[5] = {1, 2, 3, 4, 5};

    if (both_signed(1, -5, 7) != -5 || both_signed(5, 7, -5) != -5)
        return 1;
    if (both_unsigned(1, 0xfffffffbu, 7) != 0xfffffffbull || both_unsigned(5, 7, 0xfffffffbu) != 0xfffffffbull)
        return 2;
    if (mixed(1, -5, 7) != -5 || mixed(5, 7, 0xfffffffbu) != 0xfffffffbll)
        return 3;
    if (negative_or(1, 9) != -7 || negative_or(5, -9) != -8)
        return 4;
    if (ones_or(1, 9) != ~0ull || ones_or(5, 0xfffffff0u) != 0xfffffff1ull)
        return 5;
    if (word_or(1, 9) != 0xffffffffull || word_or(5, 0xfffffffeu) != 0xffffffffull)
        return 6;
    if (large_or(1, 9) != 0x80000000ll || large_or(5, -9) != -8)
        return 7;
    if (element(a + 2, 1, -2, 1) != 1 || element(a + 2, 5, -2, 1) != 4)
        return 8;
    if (inside(5, 1, 9) != 5 || inside(0, 1, 9) != 1 || inside(10, 1, 9) != 9 || inside(-3, -2, 9) != -2)
        return 9;
    return 0;
}
