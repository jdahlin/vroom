//% requires arch=x86_64
/* The x86 headers' own macros and types.  Their functions are tested by vtest x86-headers. */
#include <cpuid.h>
#include <emmintrin.h>
#include <x86intrin.h>

/* memory of another type may be read and written through a vector */
__attribute__((noinline)) static float through_vector(float *numbers)
{
    numbers[0] = 1;
    _mm_storeu_si128((__m128i *)numbers, _mm_set1_epi32(0x40000000));
    return numbers[0];
}

int main(void)
{
    __m128 rows[4];
    for (int i = 0; i < 4; i++)
        rows[i] = _mm_setr_ps(4 * i, 4 * i + 1, 4 * i + 2, 4 * i + 3);
    _MM_TRANSPOSE4_PS(rows[0], rows[1], rows[2], rows[3]);
    float out[16];
    for (int i = 0; i < 4; i++)
        _mm_storeu_ps(out + 4 * i, rows[i]);
    for (int i = 0; i < 16; i++)
        if (out[i] != 4 * (i % 4) + i / 4)
            return 1;

    void *block = _mm_malloc(100, 64);
    if (!block || (unsigned long)block % 64)
        return 2;
    _mm_prefetch((const char *)block, _MM_HINT_T0);
    _mm_prefetch(block, _MM_HINT_NTA);
    _mm_free(block);

    const unsigned int before = _mm_getcsr();
    _MM_SET_ROUNDING_MODE(_MM_ROUND_UP);
    volatile float third = 2.5f;
    const int up = _mm_cvtss_si32(_mm_set_ss(third));
    _MM_SET_ROUNDING_MODE(_MM_ROUND_DOWN);
    const int down = _mm_cvtss_si32(_mm_set_ss(third));
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
    if (up != 3 || down != 2 || _MM_GET_ROUNDING_MODE() != _MM_ROUND_DOWN ||
        _MM_GET_FLUSH_ZERO_MODE() != _MM_FLUSH_ZERO_ON ||
        _MM_GET_DENORMALS_ZERO_MODE() != _MM_DENORMALS_ZERO_ON)
        return 3;
    _mm_setcsr(before);

    unsigned int a = 0, b = 0, c = 0, d = 0;
    if (!__get_cpuid(1, &a, &b, &c, &d) || !(d & bit_SSE2))
        return 4;
    __cpuid(1, a, b, c, d);
    if (!(d & bit_SSE))
        return 5;
    if (__rdtsc() == 0 || _rdtsc() == 0)
        return 6;

    float numbers[4] = {0};
    if (through_vector(numbers) != 2)
        return 7;
    return 0;
}
