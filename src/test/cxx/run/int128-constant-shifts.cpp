/* [expr.shift] of __int128 by every constant count, which has a code of its own
   (FunctionBuilder::shift_words), against repeated shifts by one of the two words. */
extern "C" int printf(const char *, ...);
typedef unsigned long long u64;
typedef unsigned __int128 u128;
static int bad;

struct Words {
    u64 low, high;
};
static Words by_one(Words x, bool left, bool is_signed)
{
    if (left)
        return {x.low << 1, x.high << 1 | x.low >> 63};
    u64 top = is_signed ? x.high & 1ULL << 63 : 0;
    return {x.low >> 1 | x.high << 63, x.high >> 1 | top};
}
static void check(int n, char what, u128 got, u128 of, bool left, bool is_signed)
{
    Words w = {(u64)of, (u64)(of >> 64)};
    for (int i = 0; i < n; i++)
        w = by_one(w, left, is_signed);
    if ((u64)got != w.low || (u64)(got >> 64) != w.high) {
        printf("%c %d: %llx %llx, not %llx %llx\n", what, n, (u64)(got >> 64), (u64)got, w.high, w.low);
        bad++;
    }
}
__attribute__((noinline)) static int runtime(int n)
{
    return n;
}
template <int N> static void counts(u128 x)
{
    check(N, 'l', x << N, x, true, false);
    check(N, 'r', x >> N, x, false, false);
    check(N, 's', (u128)((__int128)x >> N), x, false, true);
    check(N, 'L', x << runtime(N), x, true, false);
    check(N, 'R', x >> runtime(N), x, false, false);
    check(N, 'S', (u128)((__int128)x >> runtime(N)), x, false, true);
    if constexpr (N < 127)
        counts<N + 1>(x);
}
int main()
{
    counts<0>((u128)0x8123456789abcdefULL << 64 | 0xfedcba9876543211ULL);
    counts<0>((u128)0x0123456789abcdefULL << 64 | 0x7edcba9876543210ULL);
    printf("%d bad\n", bad);
    return bad != 0;
}
