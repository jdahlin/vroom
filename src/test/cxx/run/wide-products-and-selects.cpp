/* Halves of 128-bit products, in every order, with factors in the registers a mul takes and in memory;
   and several selects on one compare, integer, float and NaN, whose flags the values between leave. */
extern "C" int printf(const char *, ...);
using U = unsigned long long;
using W = unsigned __int128;
[[gnu::noinline]] U mix(U a, U b) { W r = (W)a * b; return (U)r ^ (U)(r >> 64); }
[[gnu::noinline]] void both(U a, U b, U *low, U *high) { W r = (W)a * b; *high = (U)(r >> 64); *low = (U)r; }
[[gnu::noinline]] U factor_last(U x, U y, U a, U b) { W r = (W)b * a; return ((U)r - x) ^ ((U)(r >> 64) + y); }
[[gnu::noinline]] U square(U a) { W r = (W)a * a; return (U)r + 3 * (U)(r >> 64); }
[[gnu::noinline]] U chain(const U *p, int n) { U h = 1; for (int i = 0; i < n; i++) { W r = (W)(h ^ p[i]) * (p[i + 1] | 1); h = (U)r ^ (U)(r >> 64); } return h; }
[[gnu::noinline]] W sum(U a, U b, U c, U d) { return (W)a * b + (W)c * d; }
[[gnu::noinline]] W cross(W a, W b) { return a * b; }
[[gnu::noinline]] U many(U a, U b, U c, U d, U e, U f)
{
    W p = (W)a * b, q = (W)c * d, r = (W)e * f, s = (W)a * f, t = (W)b * e, u = (W)c * a;
    return (U)p ^ (U)(q >> 64) ^ (U)r ^ (U)(s >> 64) ^ (U)t ^ (U)(u >> 64) ^ (U)(p >> 64) ^ (U)q ^ (U)(r >> 64) ^ (U)s ^ (U)(t >> 64) ^ (U)u;
}
[[gnu::noinline]] long long high_signed(long long a, long long b) { __int128 r = (__int128)a * b; return (long long)(r >> 64) ^ (long long)r; }

template <class T> [[gnu::noinline]] long three(T x, T y, long *o, long a, long b)
{
    const bool c = x < y;
    const long p = c ? a : b;
    *o = c;
    const long q = c ? b : p + 1;
    return p * 1000 + q * 10 + (c ? 1 : 2);
}
template <class T> [[gnu::noinline]] long equal(T x, T y, long a, long b)
{
    const long p = x == y ? a : b, q = x == y ? b : 7, r = x != y ? a : 9;
    return p * 10000 + q * 100 + r;
}
[[gnu::noinline]] unsigned search(const float *a, unsigned n, float key)
{
    unsigned low = 0, high = n;
    while (low < high) {
        unsigned middle = (low + high) >> 1;
        if (a[middle] < key) low = middle + 1; else high = middle;
    }
    return low;
}
int main()
{
    const U v[] = {0, 1, 3, 0xffffffffffffffff, 0x8000000000000000, 0xa0761d6478bd642f, 0xe7037ed1a0b428db, 0xffffffff};
    for (U a : v)
        for (U b : v) {
            U low, high;
            both(a, b, &low, &high);
            W s = sum(a, b, b, a ^ 5), c = cross(((W)a << 64) | b, ((W)b << 64) | a);
            printf("%llx %llx %llx %llx %llx %llx %llx %llx %llx %llx\n", mix(a, b), low, high, factor_last(1, 2, a, b), square(a), (U)s, (U)(s >> 64), (U)(c >> 64),
                   many(a, b, a + 1, b + 1, a ^ b, 77), (U)high_signed((long long)a, (long long)b));
        }
    printf("%llx\n", chain(v, 7));
    const float nan = __builtin_nanf("");
    const float f[] = {-1, 0, 2, nan};
    for (float x : f)
        for (float y : f) {
            long o, p;
            long r = three(x, y, &o, 3, 4), s = three((long)(x == x ? x : 9), (long)(y == y ? y : 9), &p, 5, 6);
            printf("%ld %ld %ld %ld %ld %ld\n", r, o, s, p, equal(x, y, 1, 2), equal((double)x, (double)y, 3, 4));
        }
    const float sorted[] = {-3, -1, 0, 0, 2, 5, 9};
    const float keys[] = {-4, -3, 0, 1, 9, 10};
    for (float k : keys)
        printf("%u ", search(sorted, 7, k));
    printf("\n");
}
