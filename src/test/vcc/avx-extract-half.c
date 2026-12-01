/* The halves of 256- and 512-bit integer vectors: vextracti128 and
 * vextracti64x4, the low and the high one; AVX2 and AVX-512 CPUs only */
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
__attribute__((noinline, target("avx2"))) static void half128(const long long *in, long long *out)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)in);
    _mm_storeu_si128((__m128i *)out, _mm256_extracti128_si256(v, 1));
    _mm_storeu_si128((__m128i *)(out + 2), _mm256_extracti128_si256(v, 0));
}
__attribute__((noinline, target("avx512f,avx512bw"))) static void half256(const long long *in, long long *out)
{
    __m512i v = _mm512_loadu_si512(in);
    _mm256_storeu_si256((__m256i *)out, _mm512_extracti64x4_epi64(v, 1));
    _mm256_storeu_si256((__m256i *)(out + 4), _mm512_extracti64x4_epi64(v, 0));
}
__attribute__((noinline, target("avx2"))) static void permutes(const long long *in, long long *out)
{
    __m256i v = _mm256_loadu_si256((const __m256i *)in);
    __m256i w = _mm256_loadu_si256((const __m256i *)(in + 4));
    _mm256_storeu_si256((__m256i *)out, _mm256_permute4x64_epi64(v, 0x1b));
    _mm256_storeu_si256((__m256i *)(out + 4), _mm256_permute2x128_si256(v, w, 0x31));
    _mm256_storeu_si256((__m256i *)(out + 8), _mm256_permute2x128_si256(v, w, 0x20));
    _mm256_storeu_si256((__m256i *)(out + 12), _mm256_blend_epi32(v, w, 0x5a));
}
int main(void)
{
    long long in[8], out[16];

    for (int i = 0; i < 8; i++)
        in[i] = 1000 + i * 17;
    __builtin_cpu_init();
    if (__builtin_cpu_supports("avx2")) {
        permutes(in, out);
        for (int i = 0; i < 16; i++)
            printf("%lld ", out[i]);
        printf("\n");
        half128(in, out);
        printf("%lld %lld %lld %lld\n", out[0], out[1], out[2], out[3]);
    }
    if ((__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw"))) {
        half256(in, out);
        for (int i = 0; i < 8; i++)
            printf("%lld ", out[i]);
        printf("\n");
    }
    return 0;
}
#else
int main(void) { return 0; }
#endif
