// pblendvb: the second operand's byte where the mask's high bit is set
/* cxx-run-vflags: -fvir-cxx=only */
#ifdef __x86_64__
#include <smmintrin.h>
__attribute__((target("sse4.1"))) int main()
{
    __m128i a = _mm_set1_epi8(1), b = _mm_set1_epi8(2);
    __m128i m = _mm_set_epi8(-1, 0, -1, 0, -1, 0, -1, 0, -1, 0, -1, 0, -1, 0,
                             -1, 0);
    __m128i r = _mm_blendv_epi8(a, b, m);
    char out[16];
    _mm_storeu_si128(reinterpret_cast<__m128i *>(out), r);
    for (int i = 0; i < 16; i++)
        if (out[i] != (i % 2 ? 2 : 1))
            return 1;
    return 0;
}
#else
int main() { return 0; }
#endif
