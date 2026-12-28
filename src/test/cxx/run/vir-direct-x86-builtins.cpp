//% skip when=os:emscripten why=prints what only x86-64 has
// the direct VIR builder: x86-64's builtins that are lanes, stencils or one
// instruction, at their edges (shift counts past the width, NaN, values out
// of an int's range)
#include <stdio.h>
#ifdef __x86_64__
#include <emmintrin.h>
#include <x86intrin.h>

static void show(const char *name, __m128i v)
{
    unsigned w[4];
    __builtin_memcpy(w, &v, 16);
    printf("%s %08x %08x %08x %08x\n", name, w[0], w[1], w[2], w[3]);
}

__attribute__((noinline)) static void shifts(__m128i v, int n)
{
    show("sll16", _mm_slli_epi16(v, n));
    show("sll32", _mm_slli_epi32(v, n));
    show("sll64", _mm_slli_epi64(v, n));
    show("srl16", _mm_srli_epi16(v, n));
    show("srl32", _mm_srli_epi32(v, n));
    show("srl64", _mm_srli_epi64(v, n));
    show("sra16", _mm_srai_epi16(v, n));
    show("sra32", _mm_srai_epi32(v, n));
}

__attribute__((noinline)) static void floats(__m128 a, __m128 b, __m128d d)
{
    show("cvttps", _mm_cvttps_epi32(a));
    show("cvttpd", _mm_cvttpd_epi32(d));
    show("max", _mm_castps_si128(_mm_max_ps(a, b)));
    show("min", _mm_castps_si128(_mm_min_ps(a, b)));
    show("cmpnle", _mm_castps_si128(_mm_cmpnle_ps(a, b)));
    show("shuf", _mm_castps_si128(_mm_shuffle_ps(a, b, 0x1b)));
}

__attribute__((noinline)) static void lanes(__m128i v)
{
    show("shufd", _mm_shuffle_epi32(v, 0x1b));
    show("shuflo", _mm_shufflelo_epi16(v, 0x1b));
    show("shufhi", _mm_shufflehi_epi16(v, 0x1b));
    show("bsll", _mm_slli_si128(v, 3));
    show("bsrl", _mm_srli_si128(v, 3));
    show("bsll16", _mm_slli_si128(v, 16));
    show("insert", _mm_insert_epi16(v, 0x1234, 5));
    printf("extract %d %d\n", _mm_extract_epi16(v, 7), _mm_cvtsi128_si32(v));
}

int main()
{
    __m128i v = _mm_set_epi32(0x80018002, 0x7fff0001, -1, 0x12345678);
    static const int counts[] = {0, 1, 15, 16, 31, 32, 63, 64, 200, -1};
    for (int n : counts)
        shifts(v, n);
    float nan = __builtin_nanf("");
    floats(_mm_set_ps(nan, 3e9f, -2147483648.0f, -1.5f),
           _mm_set_ps(1, nan, 2, -2), _mm_set_pd(1e30, -2147483648.5));
    lanes(v);
    unsigned csr = _mm_getcsr();
    _mm_setcsr(csr | 0x8000);
    printf("csr %x\n", _mm_getcsr() & 0x8000);
    _mm_setcsr(csr);
    unsigned long long first = __rdtsc();
    unsigned processor;
    unsigned long long second = first + 1;
    /* (CPUID.80000001H:EDX bit 27: the CPU has rdtscp) */
    unsigned ax = 0x80000001u, bx, cx = 0, dx;
    asm volatile("cpuid" : "+a"(ax), "=b"(bx), "+c"(cx), "=d"(dx));
    if (dx >> 27 & 1)
        second = __rdtscp(&processor);
    _mm_mfence();
    _mm_lfence();
    _mm_clflush(&csr);
    printf("time %d\n", second > first);
    return 0;
}
#else
int main()
{
    puts("x86-64 only");
    return 0;
}
#endif
