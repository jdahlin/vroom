/* vcc-requires: cpu-has=avx2 cpu-has=avx512f cpu-has=avx512bw cpu-has=avx512dq cpu-has=avx512vl */
/* Wide vector builtins that VIR builds as one instruction: the dword compare
 * predicates other than >, ==, <, masked blends of floats and dwords, vblendvps,
 * vcvtps2dq, the reciprocals; the same results as clang's.  Does nothing on a
 * CPU without AVX-512 (the 256-bit ones need AVX2). */
#include "x86-cpu.h"
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>
#define F512 __attribute__((noinline, target("avx512f,avx512bw,avx512dq,avx512vl")))
#define F256 __attribute__((noinline, target("avx2,avx,fma")))
F512 static void wide(const float *a, const float *b, int *out, float *fout)
{
    __m512 x = _mm512_loadu_ps(a), y = _mm512_loadu_ps(b);
    __m512i i = _mm512_cvtps_epi32(x), j = _mm512_cvtps_epi32(y);
    __mmask16 ne = _mm512_cmpneq_epi32_mask(i, j), le = _mm512_cmple_epi32_mask(i, j),
              ge = _mm512_cmpge_epi32_mask(i, j);
    _mm512_storeu_ps(fout, _mm512_mask_blend_ps(ne, x, y));
    _mm512_storeu_ps(fout + 16, _mm512_mask_blend_ps(le, y, x));
    _mm512_storeu_si512(out, _mm512_mask_blend_epi32(ge, i, j));
    _mm512_storeu_ps(fout + 32, _mm512_rcp14_ps(y));
    _mm512_storeu_ps(fout + 48, _mm512_mask_floor_ps(x, (__mmask16)-1, x));
    out[16] = ne;
    out[17] = le;
    out[18] = ge;
}
F256 static void narrow(const float *a, const float *b, int *out, float *fout)
{
    __m256 x = _mm256_loadu_ps(a), y = _mm256_loadu_ps(b);
    __m256 m = _mm256_cmp_ps(x, y, _CMP_LT_OQ);
    _mm256_storeu_ps(fout, _mm256_blendv_ps(x, y, m));
    _mm256_storeu_si256((__m256i *)out, _mm256_cvtps_epi32(x));
    _mm256_storeu_ps(fout + 8, _mm256_rcp_ps(y));
}
static double sign(float x)
{
    if (x > 0)
        return 1.0;
    if (x < 0)
        return -1.0;
    return 0.0;
}
int main(void)
{
#ifdef __x86_64__
    float a[16], b[16], fout[64];
    int out[32];

    for (int k = 0; k < 16; k++) {
        a[k] = (float)((k * 7) % 11) - 3.25f;
        b[k] = (float)((k * 5) % 13) - 4.75f + (k & 1);
    }
    if (cpu_supports("avx512f") && cpu_supports("avx512bw") &&
        cpu_supports("avx512dq") && cpu_supports("avx512vl")) {
        wide(a, b, out, fout);
        for (int k = 0; k < 16; k++)
            printf("%d %g %g %g %g\n", out[k], fout[k], fout[16 + k],
                   sign(fout[32 + k]), fout[48 + k]);
        printf("%d %d %d\n", out[16], out[17], out[18]);
    }
    if (cpu_supports("avx2")) {
        narrow(a, b, out, fout);
        for (int k = 0; k < 8; k++)
            printf("%d %g %g\n", out[k], fout[k], sign(fout[8 + k]));
    }
#endif
    return 0;
}
#else
int main(void) { return 0; }
#endif
