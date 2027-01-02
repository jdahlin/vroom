/* Branches on one bit over more code than their instruction reaches (arm64: 32 KB), forward and back, in a function with an
 * asm statement and in one without, among others that reach; and i32 values that are extended where they lie. */
#define NOINLINE __attribute__((noinline))

static volatile unsigned sink;
#define STORE(i) sink = (x ^ (i)) * 3;
#define STORES_8(i) STORE(i) STORE(i + 1) STORE(i + 2) STORE(i + 3) STORE(i + 4) STORE(i + 5) STORE(i + 6) STORE(i + 7)
#define STORES_64(i)                                                                                                   \
    STORES_8(i) STORES_8(i + 8) STORES_8(i + 16) STORES_8(i + 24) STORES_8(i + 32) STORES_8(i + 40) STORES_8(i + 48)   \
        STORES_8(i + 56)
#define STORES_512(i)                                                                                                  \
    STORES_64(i) STORES_64(i + 64) STORES_64(i + 128) STORES_64(i + 192) STORES_64(i + 256) STORES_64(i + 320)         \
        STORES_64(i + 384) STORES_64(i + 448)
#define MANY_STORES STORES_512(0) STORES_512(1000) STORES_512(2000) STORES_512(3000) STORES_512(4000) STORES_512(5000)

#define BODY(between)                                                                                                  \
    unsigned rounds = 0, near = 0;                                                                                     \
    do {                                                                                                               \
        if (x & 4)                                                                                                     \
            near++;                                                                                                    \
        if (!(x & 1)) {                                                                                                \
            between MANY_STORES;                                                                                       \
        } else                                                                                                         \
            near += 100;                                                                                               \
        rounds++;                                                                                                      \
        x = x * 5 + 1;                                                                                                 \
    } while (!(x & 0x80));                                                                                             \
    return rounds * 1000 + near

NOINLINE static unsigned plain(unsigned x) { BODY(); }
NOINLINE static unsigned with_asm(unsigned x) { BODY(__asm__ volatile("");); }

/* the same, not by branches */
static unsigned expected(unsigned x)
{
    unsigned rounds = 0, near = 0;
    do {
        near += (x >> 2 & 1) + (x & 1) * 100;
        rounds++;
        x = x * 5 + 1;
    } while (!(x & 0x80));
    return rounds * 1000 + near;
}

NOINLINE static unsigned long extended(int a, int b, const int *from)
{
    unsigned long sum = (unsigned)(a + b);
    sum += (unsigned)(a - b);
    sum += (unsigned)(a >> 3);
    sum += (unsigned)(a * b);
    sum += (unsigned)*from;
    sum += (unsigned)~a;
    return sum + (unsigned)(a & -1);
}

int main(void)
{
    for (unsigned x = 0; x < 40; x++) {
        if (plain(x) != expected(x))
            return 1;
        if (with_asm(x) != expected(x))
            return 2;
    }
    int from = -7;
    if (extended(-5, 3, &from) != 0xfffffffeul + 0xfffffff8ul + 0xfffffffful + 0xfffffff1ul + 0xfffffff9ul + 4 + 0xfffffffbul)
        return 3;
    return 0;
}
