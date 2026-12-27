/* vcc-requires: cpu-has=avx512f cpu-has=avx512bw cpu-has=avx512vl */
/* The set bits of a word as indices, as CRoaring decodes a bitset: a masked
 * compress of bytes, a quarter of it widened to dwords, a masked store that
 * writes nothing past the last index; masked loads and a compressstore. */
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
#define F                                                                      \
    __attribute__((noinline,                                                   \
                   target("avx512f,avx512bw,avx512vbmi,avx512vbmi2,avx512vl")))

F static unsigned decode(unsigned long long word, unsigned base, unsigned *out)
{
    unsigned char table[64];
    for (int i = 0; i < 64; i++)
        table[i] = (unsigned char)i;
    unsigned count = (unsigned)__builtin_popcountll(word);
    if (!count)
        return 0;
    __m512i v = _mm512_maskz_compress_epi8(word, _mm512_loadu_si512(table));
    unsigned long long bits = ~0ull >> (64 - count);
    __m512i from = _mm512_set1_epi32((int)base);
#define PART(k)                                                                \
    _mm512_mask_storeu_epi32(                                                  \
        out + 16 * k, (__mmask16)(bits >> 16 * k),                             \
        _mm512_add_epi32(from, _mm512_cvtepu8_epi32(                           \
                                   _mm512_extracti32x4_epi32(v, k))))
    _mm512_mask_storeu_epi32(
        out, (__mmask16)bits,
        _mm512_add_epi32(from, _mm512_cvtepu8_epi32(_mm512_castsi512_si128(v))));
    PART(1);
    PART(2);
    PART(3);
    return count;
}

F static int signs(const signed char *p)
{
    int out[16], sum = 0;
    _mm512_storeu_si512(
        out, _mm512_cvtepi8_epi32(_mm_loadu_si128((const __m128i *)p)));
    for (int i = 0; i < 16; i++)
        sum = sum * 3 + out[i];
    return sum;
}

F static unsigned loads(const unsigned short *p, __mmask32 m)
{
    unsigned short a[32], b[32];
    unsigned sum = 0;
    _mm512_storeu_si512(a, _mm512_mask_loadu_epi16(_mm512_set1_epi16(9), m, p));
    _mm512_storeu_si512(b, _mm512_set1_epi16(4));
    _mm512_mask_compressstoreu_epi16(b, m, _mm512_loadu_si512(p));
    for (int i = 0; i < 32; i++)
        sum = sum * 31 + a[i] * 7u + b[i];
    return sum;
}
#endif

int main(void)
{
#ifdef __x86_64__
    static const unsigned long long words[] = {
        0,           1,    1ull << 63, 0x8000000080000001ull, 0xffffull,
        0x1ffffull,  ~0ull, 0xa5a5c3f00f3c9669ull};
    if (!__builtin_cpu_supports("avx512vbmi2"))
        return 0;
    for (unsigned w = 0; w < sizeof words / sizeof *words; w++) {
        unsigned out[66], n, want = 0;
        for (int i = 0; i < 66; i++)
            out[i] = 0xdeadbeef;
        n = decode(words[w], 1000, out);
        for (unsigned bit = 0; bit < 64; bit++)
            if (words[w] >> bit & 1 && out[want++] != 1000 + bit)
                return 1;
        if (want != n || out[n] != 0xdeadbeef)
            return 2;
    }
    signed char s[16];
    unsigned short h[32];
    for (int i = 0; i < 16; i++)
        s[i] = (signed char)(i * 37 - 100);
    for (int i = 0; i < 32; i++)
        h[i] = (unsigned short)(i * 7919);
    printf("%d %u %u\n", signs(s), loads(h, 0x80f0a501u), loads(h, 0));
#endif
    return 0;
}
