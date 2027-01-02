// x86-operators (arch/x64/vir/operators.cpp), x86-64's own VIR pass: the elementwise max (pcmpgtw,
// pxor, pand, pxor) becomes one pmaxsw (operator code 67), what it read goes; x + (y - z) is
// (x + y) - z, as the operators of a builtin (paddw 1 then psubw 5) with z's load behind the sum, next to its one
// user, and as VIR's own sum and difference, which the intrinsics' definitions are made of.
// ROW: x86-operators
// TARGETS: x64
// STAGE: x86-operators
// COUNT: maximum: = x86 : 1
// CHECK: maximum: = x86 v\d+, v\d+, 67$
// CHECK: update: = add
// CHECK-NEXT: update: = sub
// CHECK: joined: = x86 v0, v1, 177$
#include <emmintrin.h>
typedef short v8s __attribute__((vector_size(16)));

v8s maximum(v8s x, v8s y)
{
    return __builtin_elementwise_max(x, y);
}

__m128i update(__m128i acc, const __m128i *a, const __m128i *r)
{
    return _mm_add_epi16(acc, _mm_sub_epi16(_mm_loadu_si128(a), _mm_loadu_si128(r)));
}

/* two floats joined (promote): one unpcklps (code 177 of the operator table) */
struct pair { float x, y; } joined(float x, float y)
{
    struct pair p = {x, y};
    return p;
}
