/* vcc-requires: cpu-has=avx2 cpu-has=avx512f cpu-has=avx512bw cpu-has=f16c */
/* Half floats: vcvtph2ps and vcvtps2ph at 256 and 512 bits (F16C, AVX-512) */
#include "x86-cpu.h"
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
__attribute__((noinline, target("avx2,f16c"))) static void narrow(const float *in, unsigned short *half, float *out)
{
    __m128i h = _mm256_cvtps_ph(_mm256_loadu_ps(in), _MM_FROUND_TO_NEAREST_INT);
    _mm_storeu_si128((__m128i *)half, h);
    _mm256_storeu_ps(out, _mm256_cvtph_ps(_mm_loadu_si128((const __m128i *)half)));
}
__attribute__((noinline, target("avx512f,avx512bw"))) static void wide(const float *in, unsigned short *half, float *out)
{
    __m256i h = _mm512_cvtps_ph(_mm512_loadu_ps(in), _MM_FROUND_TO_NEAREST_INT);
    _mm256_storeu_si256((__m256i *)half, h);
    _mm512_storeu_ps(out, _mm512_cvtph_ps(_mm256_loadu_si256((const __m256i *)half)));
}
int main(void)
{
    float in[16], out[16];
    unsigned short half[16];

    for (int i = 0; i < 16; i++)
        in[i] = (float)(i - 5) * 1.37f + 0.001f * (float)i;
    if (cpu_supports("avx2") && cpu_supports("f16c")) {
        narrow(in, half, out);
        for (int i = 0; i < 8; i++)
            printf("%04x %g ", half[i], out[i]);
        printf("\n");
    }
    if (cpu_supports("avx512f") && cpu_supports("avx512bw")) {
        wide(in, half, out);
        for (int i = 0; i < 16; i++)
            printf("%04x %g ", half[i], out[i]);
        printf("\n");
    }
    return 0;
}
#else
int main(void) { return 0; }
#endif
