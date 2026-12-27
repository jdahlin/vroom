/* cxx-run-flags: -std=c++20  -fexceptions */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* A 32- or 64-byte vector returned by a call that may throw keeps all its bytes on the way to
   another register.  (The move was 16 bytes wide: simdjson's AVX-512 scanner lost every ']'
   behind the first 16 bytes of a block.) */
#include <immintrin.h>

struct Guard
{
    int *count;
    ~Guard()
    {
        ++*count;
    }
};

#define AVX2 __attribute__((noinline, target("avx2")))
#define AVX512 __attribute__((noinline, target("avx512f,avx512bw")))

static volatile int throws;

AVX2 __m256i splat32(char c)
{
    if (throws)
        throw 1;
    return _mm256_set1_epi8(c);
}
AVX2 __m256i or32(__m256i a, __m256i b)
{
    if (throws)
        throw 1;
    return _mm256_or_si256(a, b);
}
AVX2 __m256i call32(const __m256i *p, int *count)
{
    Guard guard{count};
    return or32(*p, splat32(0x20));
}

AVX512 __m512i splat64(char c)
{
    if (throws)
        throw 1;
    return _mm512_set1_epi8(c);
}
AVX512 __m512i or64(__m512i a, __m512i b)
{
    if (throws)
        throw 1;
    return _mm512_or_si512(a, b);
}
AVX512 __m512i call64(const __m512i *p, int *count)
{
    Guard guard{count};
    return or64(*p, splat64(0x20));
}

AVX2 int check32()
{
    unsigned char bytes[32];
    int count = 0;
    __m256i in = _mm256_set1_epi8(0x5d);
    _mm256_storeu_si256(reinterpret_cast<__m256i *>(bytes), call32(&in, &count));
    for (int i = 0; i < 32; i++)
        if (bytes[i] != 0x7d)
            return 1;
    if (count != 1)
        return 3;
    return 0;
}

AVX512 int check64()
{
    unsigned char bytes[64];
    int count = 0;
    __m512i in = _mm512_set1_epi8(0x5d);
    _mm512_storeu_si512(bytes, call64(&in, &count));
    for (int i = 0; i < 64; i++)
        if (bytes[i] != 0x7d)
            return 4;
    if (count != 1)
        return 6;
    return 0;
}

int main()
{
    int result = 0;
    if (__builtin_cpu_supports("avx2"))
        result = check32();
    if (!result && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw"))
        result = check64();
    return result;
}
