/* vcc-requires: cpu=x86_64 */
/* Vectors read through pointers of every alignment: only one that promises 16 bytes may be an SSE
   operation's operand in memory, which faults on any other address. */
#include <emmintrin.h>
#include <stdio.h>
#include <string.h>
#define NI __attribute__((noinline))

typedef int int4_u __attribute__((vector_size(16), aligned(4)));
struct __attribute__((packed)) after_a_byte {
    char c;
    __m128i v;
};

NI __m128i choice(int k, const __m128i *a, const __m128i_u *u, __m128i x)
{
    return _mm_add_epi32(x, k ? *a : *u);
}
NI __m128i choice_of_loads(int k, const __m128i *a, const __m128i_u *u, __m128i x)
{
    __m128i v = k ? _mm_load_si128(a) : _mm_loadu_si128(u);
    return _mm_add_epi32(x, v);
}
NI __m128i packed(const struct after_a_byte *p, __m128i x)
{
    return _mm_add_epi32(x, p->v);
}
NI __m128i copied(const void *p, __m128i x)
{
    __m128i v;
    memcpy(&v, p, sizeof v);
    return _mm_add_epi32(x, v);
}
NI __m128i copied_from_vector(const __m128i_u *p, __m128i x)
{
    __m128i v;
    memcpy(&v, p, sizeof v);
    return _mm_add_epi32(x, v);
}
NI __m128i of_ints(const int4_u *p, __m128i x)
{
    return _mm_add_epi32(x, (__m128i)*p);
}
NI __m128i alternating(const __m128i *a, const __m128i_u *u, __m128i x)
{
    __m128i sum = _mm_setzero_si128();
    for (int i = 0; i < 4; i++)
        sum = _mm_add_epi32(sum, _mm_xor_si128(x, i & 1 ? a[i] : u[i]));
    return sum;
}
static const char rows[4][16] = {{1}, {2, 1}, {3, 0, 1}, {4, 0, 0, 1}};
NI __m128i row(int i, int at, __m128i x)
{
    x = _mm_add_epi32(x, _mm_loadu_si128((const __m128i_u *)&rows[i & 3]));
    return _mm_add_epi32(x, _mm_loadu_si128((const __m128i_u *)&rows[i & 1][at & 15]));
}

static void print(__m128i v)
{
    int lane[4];
    memcpy(lane, &v, sizeof lane);
    printf("%d %d %d %d\n", lane[0], lane[1], lane[2], lane[3]);
}

int main(void)
{
    static __m128i a[5];
    char *bytes = (char *)a;
    for (int i = 0; i < 80; i++)
        bytes[i] = (char)(i * 7);
    const __m128i x = _mm_set1_epi32(3);
    const __m128i_u *u = (const __m128i_u *)(bytes + 1);
    print(choice(1, a, u, x));
    print(choice(0, a, u, x));
    print(choice_of_loads(1, a, u, x));
    print(choice_of_loads(0, a, u, x));
    print(packed((const struct after_a_byte *)bytes, x));
    print(copied(u, x));
    print(copied_from_vector(u, x));
    print(of_ints((const int4_u *)(bytes + 4), x));
    print(alternating(a, u, x));
    print(row(2, 5, x));
    return 0;
}
