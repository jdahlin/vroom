// [expr.cond]/1 the smaller and the larger of two bytes and sums that stop at 255, in rows of every
// length up to 40 at every offset: eight and four bytes at a time and the rest by one.
extern "C" int printf(const char *, ...);
using u8 = unsigned char;

__attribute__((noinline)) void add(u8 *p, int n, u8 a)
{
    for (int i = 0; i < n; i++) {
        int s = p[i] + a;
        p[i] = s < 255 ? s : 255;
    }
}
__attribute__((noinline)) void add_rows(u8 *__restrict d, const u8 *__restrict a, const u8 *__restrict b, int n)
{
    for (int i = 0; i < n; i++) {
        int s = a[i] + b[i];
        d[i] = s > 255 ? 255 : s;
    }
}
__attribute__((noinline)) void larger(u8 *d, const u8 *a, const u8 *b, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] > b[i] ? a[i] : b[i];
}
__attribute__((noinline)) void smaller(u8 *__restrict d, const u8 *__restrict a, int bound, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] <= (bound & 255) ? a[i] : bound & 255;
}
__attribute__((noinline)) void subtract(u8 *p, int n, u8 a)
{
    for (int i = 0; i < n; i++) {
        int s = p[i] - a;
        p[i] = s < 255 ? s : 255;
    }
}

int main()
{
    u8 a[64], b[64], d[64];
    unsigned hash = 1;
    int wrong = 0;
    for (int at = 0; at < 4; at++)
        for (int n = 0; n <= 40; n++)
            for (int k = 0; k < 5; k++) {
                auto fill = [&] {
                    for (int i = 0; i < 64; i++) {
                        a[i] = static_cast<u8>(i * 37 + n * 11);
                        b[i] = static_cast<u8>(255 - i * 29 + k * 60);
                        d[i] = static_cast<u8>(i);
                    }
                };
                auto mix = [&](const u8 *row) {
                    for (int i = 0; i < 64; i++)
                        hash = hash * 31 + row[i];
                };
                fill();
                add(a + at, n, static_cast<u8>(k * 63));
                wrong += n + at < 64 && a[at + n] != static_cast<u8>((at + n) * 37 + n * 11);
                mix(a), fill();
                add_rows(d + at, a + 1, b + 2, n);
                wrong += d[at + n] != at + n;
                mix(d), fill();
                larger(d + at, a, b, n);
                mix(d), fill();
                larger(a + at + 1, a + at, b, n); // each byte is read after the one before is written
                mix(a), fill();
                smaller(d + at, a, k * 63, n);
                mix(d), fill();
                subtract(a + at, n, static_cast<u8>(k * 63));
                mix(a);
            }
    printf("%08x %d\n", hash, wrong);
}
