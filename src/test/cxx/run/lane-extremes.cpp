/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx2 */
/* x < y ? x : y of integer lanes, signed and unsigned, in every size and spelling, by SSE2, SSE4.1
   and AVX2: the lanes next to where the sign changes, and choices that are no minimum or maximum. */
extern "C" int printf(const char *, ...);
#define VECTOR(T, N, B) typedef T N __attribute__((vector_size(B)))
VECTOR(signed char, SB, 16); VECTOR(short, SW, 16); VECTOR(int, SD, 16);
VECTOR(unsigned char, UB, 16); VECTOR(unsigned short, UW, 16); VECTOR(unsigned, UD, 16);
VECTOR(signed char, SB2, 32); VECTOR(short, SW2, 32); VECTOR(int, SD2, 32);
VECTOR(unsigned char, UB2, 32); VECTOR(unsigned short, UW2, 32); VECTOR(unsigned, UD2, 32);

template <class V, class E> void show(const V &v)
{
    unsigned h = 0;
    for (unsigned i = 0; i < sizeof(V) / sizeof(E); i++)
        h = h * 31 + (unsigned)((const E *)&v)[i];
    printf(" %x", h);
}
#define CHOICES(NAME, TARGET)                                                                    \
    template <class V, class E> TARGET [[gnu::noinline]] void NAME(const V *p, const V *q)       \
    {                                                                                            \
        V x = *p, y = *q, r[12];                                                                 \
        const V k = V{} + (E)100, high = V{} + (E)-3;                                            \
        r[0] = x < y ? x : y;                                                                    \
        r[1] = x > y ? x : y;                                                                    \
        r[2] = x <= y ? x : y;                                                                   \
        r[3] = x >= y ? x : y;                                                                   \
        r[4] = x < y ? y : x;                                                                    \
        r[5] = x > y ? y : x;                                                                    \
        r[6] = x < k ? x : k;                                                                    \
        r[7] = x > high ? x : high;                                                              \
        r[8] = (V)((x < y) & (decltype(x < y))x) | (V)(~(x < y) & (decltype(x < y))y);           \
        r[9] = x < y ? x : k;     /* a value that was not compared */                            \
        r[10] = x == y ? x : y;                                                                  \
        r[11] = x < k ? k : high; /* neither side */                                             \
        for (const V &v : r)                                                                     \
            show<V, E>(v);                                                                       \
        printf("\n");                                                                            \
    }
CHOICES(sse2, )
CHOICES(sse41, __attribute__((target("sse4.1"))))
CHOICES(avx2, __attribute__((target("avx2"))))

/* a signed compare that chooses between the same bits as unsigned lanes, and the other way round:
   the compare's sign counts, not the values' */
[[gnu::noinline]] UW mixed(UW x, UW y) { return (SW)x < (SW)y ? x : y; }
[[gnu::noinline]] SD mixed(SD x, SD y) { return (UD)x < (UD)y ? x : y; }
/* a compare of words that chooses dwords' worth of bits is one of words still */
[[gnu::noinline]] SD halves(SD x, SD y) { SW c = (SW)x < (SW)y; return (SD)((c & (SW)x) | (~c & (SW)y)); }

template <class V, class E> void fill(V *v, unsigned seed)
{
    const E ends[] = {0, 1, (E)-1, (E)-2, (E)(1ull << (sizeof(E) * 8 - 1)), (E)((1ull << (sizeof(E) * 8 - 1)) - 1), 100, 99};
    for (unsigned i = 0; i < sizeof(V) / sizeof(E); i++, seed = seed * 1103515245 + 12345)
        ((E *)v)[i] = ends[seed >> 16 & 7];
}
template <class V, class E> void narrow(unsigned seed)
{
    V x, y;
    fill<V, E>(&x, seed), fill<V, E>(&y, seed + 77);
    sse2<V, E>(&x, &y), sse41<V, E>(&x, &y), avx2<V, E>(&x, &y);
}
template <class V, class E> void wide(unsigned seed)
{
    V x, y;
    fill<V, E>(&x, seed), fill<V, E>(&y, seed + 77);
    avx2<V, E>(&x, &y);
}
int main()
{
    for (unsigned seed = 1; seed < 6; seed++) {
        narrow<SB, signed char>(seed), narrow<SW, short>(seed), narrow<SD, int>(seed);
        narrow<UB, unsigned char>(seed), narrow<UW, unsigned short>(seed), narrow<UD, unsigned>(seed);
        wide<SB2, signed char>(seed), wide<SW2, short>(seed), wide<SD2, int>(seed);
        wide<UB2, unsigned char>(seed), wide<UW2, unsigned short>(seed), wide<UD2, unsigned>(seed);
        UW a, b;
        SD c, d;
        fill<UW, unsigned short>(&a, seed), fill<UW, unsigned short>(&b, seed + 5);
        fill<SD, int>(&c, seed), fill<SD, int>(&d, seed + 5);
        show<UW, unsigned short>(mixed(a, b)), show<SD, int>(mixed(c, d)), show<SD, int>(halves(c, d));
        printf("\n");
    }
}
