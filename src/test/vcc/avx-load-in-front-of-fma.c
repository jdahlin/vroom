/* A vector load right in front of a fused multiply-add that does not read it stays a load: it was
   folded into the fma as an operand, so the load was lost and the fma computed with it. */
#include <stdio.h>
#ifdef __x86_64__
#include <immintrin.h>

#define NEW __attribute__((noinline))
#define AVX2 NEW __attribute__((target("avx2,fma")))
#define AVX512 NEW __attribute__((target("avx512f,avx512bw,avx512dq,avx512vl,fma")))

AVX2 static __m256 floats(float *p, __m256 a, __m256 b, __m256 c)
{
	__m256 x = _mm256_loadu_ps(p);
	__m256 y = _mm256_fmadd_ps(a, b, c);

	_mm256_storeu_ps(p, y);
	return _mm256_div_ps(x, y);
}

AVX2 static __m256d doubles(double *p, __m256d a, __m256d b, __m256d c)
{
	__m256d x = _mm256_loadu_pd(p);
	__m256d y = _mm256_fmadd_pd(a, b, c);

	_mm256_storeu_pd(p, y);
	return _mm256_div_pd(x, y);
}

/* (read by the fma: each of its three operands) */
AVX2 static __m256 read_by_it(const float *p, __m256 a, __m256 b)
{
	__m256 first = _mm256_fmadd_ps(_mm256_loadu_ps(p), a, b);
	__m256 second = _mm256_fmadd_ps(first, _mm256_loadu_ps(p + 8), b);

	return _mm256_fmadd_ps(second, a, _mm256_loadu_ps(p + 16));
}

AVX512 static __m512 wide_floats(float *p, __m512 a, __m512 b, __m512 c)
{
	__m512 x = _mm512_loadu_ps(p);
	__m512 y = _mm512_fmadd_ps(a, b, c);

	_mm512_storeu_ps(p, y);
	return _mm512_div_ps(x, y);
}

AVX512 static __m512d wide_doubles(double *p, __m512d a, __m512d b, __m512d c)
{
	__m512d x = _mm512_loadu_pd(p);
	__m512d y = _mm512_fmadd_pd(a, b, c);

	_mm512_storeu_pd(p, y);
	return _mm512_div_pd(x, y);
}

/* (a constant in every lane is a memory operand too) */
AVX512 static __m512 constant_in_front(float *p, __m512 a, __m512 b, __m512 c)
{
	__m512 x = _mm512_set1_ps(100);
	__m512 y = _mm512_fmadd_ps(a, b, c);

	_mm512_storeu_ps(p, y);
	return _mm512_div_ps(x, y);
}

AVX2 static void with_avx2(void)
{
	float f[24], r[8];
	double d[4], s[4];

	for (int i = 0; i < 24; i++)
		f[i] = 100;
	for (int i = 0; i < 4; i++)
		d[i] = 100;
	_mm256_storeu_ps(r, floats(f, _mm256_set1_ps(2), _mm256_set1_ps(3), _mm256_set1_ps(4)));
	printf("%g %g\n", r[7], f[7]);
	_mm256_storeu_pd(s, doubles(d, _mm256_set1_pd(2), _mm256_set1_pd(3), _mm256_set1_pd(4)));
	printf("%g %g\n", s[3], d[3]);
	_mm256_storeu_ps(r, read_by_it(f, _mm256_set1_ps(2), _mm256_set1_ps(3)));
	printf("%g\n", r[7]);
}

AVX512 static void with_avx512(void)
{
	float f[16], r[16];
	double d[8], s[8];

	for (int i = 0; i < 16; i++)
		f[i] = 100;
	for (int i = 0; i < 8; i++)
		d[i] = 100;
	_mm512_storeu_ps(r, wide_floats(f, _mm512_set1_ps(2), _mm512_set1_ps(3), _mm512_set1_ps(4)));
	if (r[15] != 10 || f[15] != 10)
		printf("wide floats: %g %g\n", r[15], f[15]);
	_mm512_storeu_pd(s, wide_doubles(d, _mm512_set1_pd(2), _mm512_set1_pd(3), _mm512_set1_pd(4)));
	if (s[7] != 10 || d[7] != 10)
		printf("wide doubles: %g %g\n", s[7], d[7]);
	_mm512_storeu_ps(r, constant_in_front(f, _mm512_set1_ps(2), _mm512_set1_ps(3), _mm512_set1_ps(4)));
	if (r[15] != 10 || f[15] != 10)
		printf("a constant: %g %g\n", r[15], f[15]);
}

#endif

int main(void)
{
#ifdef __x86_64__
	if (!__builtin_cpu_supports("avx2") || !__builtin_cpu_supports("fma")) {
		printf("10 10\n10 10\n4706\n"); /* (nothing to run) */
		return 0;
	}
	with_avx2();
	if (__builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512dq") &&
	    __builtin_cpu_supports("avx512vl"))
		with_avx512();
#else
	printf("10 10\n10 10\n4706\n");
#endif
	return 0;
}
