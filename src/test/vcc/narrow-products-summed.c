/* Sums of products of elements of 1 and 2 bytes, with a sign and without, and of distances of bytes, of every count up to
 * 70, known and not: the same as one element at a time.  The elements at their extremes, and mixed. */
#define NOINLINE __attribute__((noinline))
typedef signed char s8;
typedef unsigned char u8;
typedef short s16;
typedef unsigned short u16;

/* (unsigned sums: products of shorts wrap) */
#define PRODUCTS(name, A, B)                                                                                           \
    NOINLINE static unsigned name(const A *a, const B *b, int n)                                                       \
    {                                                                                                                  \
        unsigned sum = 7;                                                                                              \
        for (int i = 0; i < n; i++)                                                                                    \
            sum += (unsigned)a[i] * (unsigned)b[i];                                                                    \
        return sum;                                                                                                    \
    }                                                                                                                  \
    NOINLINE static unsigned name##_one_by_one(const A *a, const B *b, int n)                                          \
    {                                                                                                                  \
        unsigned sum = 7;                                                                                              \
        for (int i = 0; i < n; i++) {                                                                                  \
            sum += (unsigned)a[i] * (unsigned)b[i];                                                                    \
            __asm__ volatile("");                                                                                      \
        }                                                                                                              \
        return sum;                                                                                                    \
    }
PRODUCTS(signed_bytes, s8, s8)
PRODUCTS(unsigned_bytes, u8, u8)
PRODUCTS(mixed_bytes, u8, s8)
PRODUCTS(signed_shorts, s16, s16)
PRODUCTS(mixed_shorts, u16, s16)

NOINLINE static unsigned apart_one_by_one(const u8 *a, const u8 *b, int n)
{
    unsigned sum = 3;
    for (int i = 0; i < n; i++) {
        int d = a[i] - b[i];
        sum += d < 0 ? -d : d;
        __asm__ volatile("");
    }
    return sum;
}
#define COUNT(n)                                                                                                       \
    NOINLINE static int product_##n(const s8 *a, const s8 *b)                                                          \
    {                                                                                                                  \
        int sum = 7;                                                                                                   \
        for (int i = 0; i < n; i++)                                                                                    \
            sum += a[i] * b[i];                                                                                        \
        return sum;                                                                                                    \
    }                                                                                                                  \
    NOINLINE static unsigned apart_##n(const u8 *a, const u8 *b)                                                       \
    {                                                                                                                  \
        unsigned sum = 3;                                                                                              \
        for (int i = 0; i < n; i++) {                                                                                  \
            int d = a[i] - b[i];                                                                                       \
            sum += d < 0 ? -d : d;                                                                                     \
        }                                                                                                              \
        return sum;                                                                                                    \
    }
#define COUNTS(X) X(7) X(8) X(9) X(12) X(15) X(16) X(17) X(23) X(24) X(25) X(31) X(32) X(33) X(40) X(48) X(64) X(65)
COUNTS(COUNT)

static union { u8 bytes[160]; u16 shorts[80]; } a, b;

static int differs(void)
{
    for (int n = 0; n <= 70; n++) {
        if (signed_bytes((s8 *)a.bytes, (s8 *)b.bytes, n) != signed_bytes_one_by_one((s8 *)a.bytes, (s8 *)b.bytes, n))
            return 1;
        if (unsigned_bytes(a.bytes, b.bytes, n) != unsigned_bytes_one_by_one(a.bytes, b.bytes, n))
            return 2;
        if (mixed_bytes(a.bytes, (s8 *)b.bytes, n) != mixed_bytes_one_by_one(a.bytes, (s8 *)b.bytes, n))
            return 3;
        if (signed_shorts((s16 *)a.shorts, (s16 *)b.shorts, n) !=
            signed_shorts_one_by_one((s16 *)a.shorts, (s16 *)b.shorts, n))
            return 4;
        if (mixed_shorts(a.shorts, (s16 *)b.shorts, n) != mixed_shorts_one_by_one(a.shorts, (s16 *)b.shorts, n))
            return 5;
    }
#define CHECK(n)                                                                                                       \
    if ((unsigned)product_##n((s8 *)a.bytes, (s8 *)b.bytes) !=                                                         \
            signed_bytes_one_by_one((s8 *)a.bytes, (s8 *)b.bytes, n) ||                                                \
        apart_##n(a.bytes, b.bytes) != apart_one_by_one(a.bytes, b.bytes, n))                                          \
        return 6;
    COUNTS(CHECK)
    return 0;
}

int main(void)
{
    static const u8 extremes[] = {0x80, 0xff, 0x7f, 0};
    for (int i = 0; i < 16; i++) {
        for (int k = 0; k < 160; k++) {
            a.bytes[k] = extremes[i & 3];
            b.bytes[k] = extremes[i >> 2];
        }
        if (differs())
            return 1;
    }
    unsigned x = 1;
    for (int k = 0; k < 160; k++) {
        a.bytes[k] = (x = x * 1103515245 + 12345) >> 16;
        b.bytes[k] = (x = x * 1103515245 + 12345) >> 16;
    }
    return differs();
}
