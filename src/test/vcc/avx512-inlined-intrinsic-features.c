/* An always-inlined intrinsic whose own target lacks a feature its code
   uses, in a caller that has it: _mm512_popcnt_epi8 (avx512bitalg) in a
   function that also has avx512vl.  Run only where the CPU has them. */
#if defined(__x86_64__)
#include <immintrin.h>

__attribute__((noinline, target("avx512f,avx512bw,avx512vl,avx512bitalg")))
static int count(const unsigned char *p)
{
    unsigned char out[64];
    _mm512_storeu_si512(out, _mm512_popcnt_epi8(_mm512_loadu_si512(p)));
    return out[0] * 100 + out[63];
}

int main(void)
{
    unsigned char in[64] = {7};
    in[63] = 3;
    if (__builtin_cpu_supports("avx512bitalg") && __builtin_cpu_supports("avx512vl"))
        return count(in) != 302;
    return 0;
}
#else
int main(void) { return 0; }
#endif
