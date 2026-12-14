/* vcc-requires: cpu-has=avx2 cpu-has=avx512f */
/* VIR lowering of AVX/AVX2/AVX-512 builtins: rsqrtps, rsqrt14ps, cvttpd2dq,
 * vinsertf128_si256, vpermi2pd, vptest (testz/testc), and gathers with a local
 * all-ones mask vector. */
#include "x86-cpu.h"
int printf(const char *, ...);
#ifdef __x86_64__
#include <immintrin.h>

typedef int I32x8 __attribute__((vector_size(32)));
typedef int I32x4 __attribute__((vector_size(16)));
typedef long long I64x4 __attribute__((vector_size(32)));

__attribute__((noinline, target("avx2"))) static void test_avx2(
    const float *fin, float *fout, const double *din, int *iout,
    const int *gbase, const int *gidx, int *gout,
    const long long *qbase, long long *qout, int *ptest_out)
{
    __m256 vf = _mm256_loadu_ps(fin);
    _mm256_storeu_ps(fout, _mm256_rsqrt_ps(vf));

    __m256d vd = _mm256_loadu_pd(din);
    __m128i vi = _mm256_cvttpd_epi32(vd);
    __m256i v2 = _mm256_setzero_si256();
    v2 = _mm256_insertf128_si256(v2, vi, 1);
    _mm256_storeu_si256((__m256i *)iout, v2);

    __m256i a = _mm256_set1_epi32(0x5);
    __m256i b = _mm256_set1_epi32(0x2);
    __m256i c = _mm256_set1_epi32(0x7);
    ptest_out[0] = _mm256_testz_si256(a, b);
    ptest_out[1] = _mm256_testz_si256(a, c);
    ptest_out[2] = _mm256_testc_si256(c, a);
    ptest_out[3] = _mm256_testc_si256(a, c);

    I32x8 zero = {0, 0, 0, 0, 0, 0, 0, 0};
    I32x8 mask = {-1, -1, -1, -1, -1, -1, -1, -1};
    I32x8 ix = *(const I32x8 *)gidx;
    I32x8 gv = __builtin_ia32_gatherd_d256(zero, gbase, ix, mask, 4);
    I32x8 ngv = ~gv;
    *(I32x8 *)gout = ~ngv;

    I64x4 qzero = {0, 0, 0, 0};
    I64x4 qmask = {-1, -1, -1, -1};
    I32x4 qix = *(const I32x4 *)gidx;
    I64x4 qv = __builtin_ia32_gatherd_q256(qzero, qbase, qix, qmask, 8);
    *(I64x4 *)qout = qv;
}

__attribute__((noinline, target("avx512f"))) static void test_avx512(
    const float *fin, float *fout, const double *a, const double *b,
    const long long *idx, double *dout)
{
    __m512 vf = _mm512_loadu_ps(fin);
    _mm512_storeu_ps(fout, _mm512_rsqrt14_ps(vf));

    __m512d va = _mm512_loadu_pd(a);
    __m512d vb = _mm512_loadu_pd(b);
    __m512i vi = _mm512_loadu_si512(idx);
    _mm512_storeu_pd(dout, _mm512_permutex2var_pd(va, vi, vb));
}

int main(void)
{
    float fin[16], fout[16];
    double din[8] = {1.9, -2.7, 3.1, -4.8, 5.0, 6.0, 7.0, 8.0};
    double d2[8] = {10.0, 20.0, 30.0, 40.0, 50.0, 60.0, 70.0, 80.0};
    double dout[8];
    long long pidx[8] = {0, 8, 1, 9, 7, 15, 3, 12};
    int iout[8], gbase[16];
    int gidx[8] __attribute__((aligned(32))) = {3, 1, 7, 0, 5, 2, 6, 4};
    int gout[8] __attribute__((aligned(32)));
    long long qbase[16], qout[4] __attribute__((aligned(32)));
    int ptest_out[4];

    for (int i = 0; i < 16; i++) {
        fin[i] = (float)((i + 1) * (i + 1));
        gbase[i] = i * 11 + 3;
        qbase[i] = (long long)i * 1000003ll + 5;
    }
    if (cpu_supports("avx2")) {
        test_avx2(fin, fout, din, iout, gbase, gidx, gout, qbase, qout,
                  ptest_out);
        for (int i = 0; i < 8; i++)
            printf("%.2f ", (double)fout[i]);
        for (int i = 0; i < 8; i++)
            printf("%d ", iout[i]);
        for (int i = 0; i < 4; i++)
            printf("%d ", ptest_out[i]);
        for (int i = 0; i < 8; i++)
            printf("%d ", gout[i]);
        for (int i = 0; i < 4; i++)
            printf("%lld ", qout[i]);
        printf("\n");
    }
    if (cpu_supports("avx512f")) {
        test_avx512(fin, fout, din, d2, pidx, dout);
        for (int i = 0; i < 16; i++)
            printf("%.2f ", (double)fout[i]);
        for (int i = 0; i < 8; i++)
            printf("%.1f ", dout[i]);
        printf("\n");
    }
    return 0;
}
#else
int main(void) { return 0; }
#endif
