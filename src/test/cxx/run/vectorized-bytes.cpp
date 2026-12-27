// Loops over arrays of bytes (and 16-bit numbers) on 16-bit lanes: every pair of bytes, every
// count around the vectors' size, overlapping arrays, and values that leave a byte or a lane;
// each against the same work done one element at a time through volatile.
extern "C" int printf(const char *, ...);

typedef unsigned char u8;
typedef unsigned short u16;

static inline unsigned divide(unsigned a, unsigned b)
{
    unsigned p = a * b + 128;
    return (p + (p >> 8)) >> 8;
}

#define KERNEL(name, type, expression)                                                             \
    __attribute__((noinline)) static void name(type *d, const type *s, int k, int n)               \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] = (type)(expression);                                                             \
    }                                                                                              \
    __attribute__((noinline)) static void name##_slow(volatile type *d, const volatile type *s,    \
                                                      int k, int n)                                \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] = (type)(expression);                                                             \
    }

KERNEL(scale, u8, divide(s[i], (u8)k))
KERNEL(over, u8, s[i] + d[i] - divide(s[i], d[i]))
KERNEL(invert, u8, 255 - s[i])
KERNEL(wrap, u8, s[i] * 3 + k)
KERNEL(below, u8, s[i] - k)
KERNEL(product, u8, (s[i] * s[i] * 3) >> 8)
KERNEL(difference, u8, (s[i] - (int)d[i]) >> 1)
KERNEL(narrowed, u8, ((u8)(s[i] * 5) + 1) >> 1)
KERNEL(copied, u8, s[i])
KERNEL(filled, u8, k)
KERNEL(halves, u16, (s[i] >> 3) * 5)
KERNEL(halves_wrap, u16, ((u16)(s[i] * 7) >> 2) ^ k)

template <class T>
static int check(void (*fast)(T *, const T *, int, int),
                 void (*slow)(volatile T *, const volatile T *, int, int), int apart)
{
    static T a[900], b[900];
    int wrong = 0;

    for (int n = 0; n < 70; n++)
        for (int k = 0; k < 256; k += 51) {
            for (int i = 0; i < 900; i++)
                a[i] = b[i] = (T)(i * 40503u >> 3);
            fast(a + 300, a + 300 + apart, k, n);
            slow(b + 300, b + 300 + apart, k, n);
            for (int i = 0; i < 900; i++)
                wrong += a[i] != b[i];
        }
    return wrong;
}

template <class T>
static void report(const char *name, void (*fast)(T *, const T *, int, int),
                   void (*slow)(volatile T *, const volatile T *, int, int))
{
    int wrong = 0;
    const int distances[] = {200, -200, 0, 1, -1, 7, -7, 8, -8, 9, -9, 16, -16};
    for (int apart : distances)
        wrong += check(fast, slow, apart);
    printf("%s %d\n", name, wrong);
}

__attribute__((noinline)) static void downward(u8 *d, const u8 *s, int n)
{
    for (int i = n - 1; i >= 0; i--)
        d[i] = (u8)(s[i] ^ 0x5a);
}

int main()
{
    static u8 all[256], other[256], out[256];
    int wrong = 0;

    for (int i = 0; i < 256; i++)
        all[i] = (u8)i;
    for (int k = 0; k < 256; k++) {
        scale(out, all, k, 256);
        for (int i = 0; i < 256; i++) {
            wrong += out[i] != (i * k * 2 + 255) / 510;
            other[i] = (u8)k;
        }
        over(other, all, 0, 256);
        for (int i = 0; i < 256; i++)
            wrong += other[i] != i + k - (i * k * 2 + 255) / 510;
    }
    downward(out + 3, all + 1, 200);
    for (int i = 0; i < 200; i++)
        wrong += out[i + 3] != (u8)((i + 1) ^ 0x5a);
    printf("pairs %d\n", wrong);
    report("scale", scale, scale_slow);
    report("over", over, over_slow);
    report("invert", invert, invert_slow);
    report("wrap", wrap, wrap_slow);
    report("below", below, below_slow);
    report("product", product, product_slow);
    report("difference", difference, difference_slow);
    report("narrowed", narrowed, narrowed_slow);
    report("copied", copied, copied_slow);
    report("filled", filled, filled_slow);
    report("halves", halves, halves_slow);
    report("halves_wrap", halves_wrap, halves_wrap_slow);
    return 0;
}
