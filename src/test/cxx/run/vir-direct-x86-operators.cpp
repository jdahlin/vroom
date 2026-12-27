//% skip when=os:emscripten why=prints what only x86-64 has
// the direct VIR builder: vectors as whole values and x86's operators on them
// (shuffles, shifts, min and max, saturation, compares, zero extension,
// 256-bit arithmetic), and a static helper of intrinsics inlined
#include <stdio.h>
#ifdef __x86_64__
#include <immintrin.h>

template <class V> static void show(const char *name, const V &v)
{
    unsigned w[sizeof(V) / 4];
    __builtin_memcpy(w, &v, sizeof(V));
    printf("%s", name);
    for (unsigned i = 0; i < sizeof(V) / 4; i++)
        printf(" %08x", w[i]);
    printf("\n");
}

typedef unsigned char u8x8 __attribute__((vector_size(8)));
typedef unsigned short u16x8 __attribute__((vector_size(16)));

__attribute__((noinline)) static void narrow(__m128i a, __m128i b, int n)
{
    show("unpacklo", _mm_unpacklo_epi8(a, b));
    show("unpackhi", _mm_unpackhi_epi16(a, b));
    show("shuffle32", _mm_shuffle_epi32(a, 0x4e));
    show("shufflelo", _mm_shufflelo_epi16(a, 0x1b));
    show("sra", _mm_srai_epi16(a, 8));
    show("sra-over", _mm_srai_epi32(a, 40));
    show("sll-count", _mm_slli_epi16(a, n));
    show("srl-count", _mm_srli_epi64(a, n));
    show("madd", _mm_madd_epi16(a, b));
    show("add8", _mm_add_epi8(a, b));
    show("min16", _mm_min_epi16(a, b));
    show("max16", _mm_max_epi16(a, b));
    show("minu8", _mm_min_epu8(a, b));
    show("maxu8", _mm_max_epu8(a, b));
    show("adds8", _mm_adds_epi8(a, b));
    show("adds16u", _mm_adds_epu16(a, b));
    show("subs16", _mm_subs_epi16(a, b));
    show("subs8u", _mm_subs_epu8(a, b));
    show("gt32", _mm_cmpgt_epi32(a, b));
    show("lt8", _mm_cmplt_epi8(a, b));
    show("eq16", _mm_cmpeq_epi16(a, b));
    printf("movemask %d %d\n", _mm_movemask_epi8(a),
           _mm_movemask_ps(_mm_castsi128_ps(b)));
    u8x8 low = __builtin_shufflevector((__v16qu)a, (__v16qu)a, 0, 1, 2, 3, 4,
                                       5, 6, 7);
    show("low", low);
    show("extended", __builtin_convertvector(low, u16x8));
}

__attribute__((target("avx2"))) static void add_dot(__m256i &sum, __m256i a,
                                                    __m256i b)
{
    __m256i p = _mm256_maddubs_epi16(a, b);
    p = _mm256_madd_epi16(p, _mm256_set1_epi16(1));
    sum = _mm256_add_epi32(sum, p);
}

__attribute__((target("avx2"), noinline)) static void
wide(const __m256i *p, int n)
{
    __m256i a = p[0], b = p[1], sum = a;
    add_dot(sum, a, b);
    add_dot(sum, b, a);
    show("dot", sum);
    show("add16", _mm256_add_epi16(a, b));
    show("sub32", _mm256_sub_epi32(a, b));
    show("mul16", _mm256_mullo_epi16(a, b));
    show("xor", _mm256_xor_si256(a, b));
    show("min16", _mm256_min_epi16(a, b));
    show("max8u", _mm256_max_epu8(a, b));
    show("adds16", _mm256_adds_epi16(a, b));
    show("gt32", _mm256_cmpgt_epi32(a, b));
    show("mulhi", _mm256_mulhi_epi16(a, b));
    show("packus", _mm256_packus_epi16(a, b));
    show("srai", _mm256_srai_epi16(a, 6));
    show("slli-count", _mm256_slli_epi16(a, n));
    printf("movemask %d\n", _mm256_movemask_ps(_mm256_castsi256_ps(a)));
}

int main()
{
    __m256i v[2];
    unsigned char bytes[64];
    for (int i = 0; i < 64; i++)
        bytes[i] = (unsigned char)(i * 73 + 29);
    __builtin_memcpy(v, bytes, 64);
    narrow(_mm_loadu_si128((const __m128i *)bytes),
           _mm_loadu_si128((const __m128i *)(bytes + 21)), 3);
    narrow(_mm_loadu_si128((const __m128i *)(bytes + 40)),
           _mm_loadu_si128((const __m128i *)(bytes + 7)), 70);
    if (__builtin_cpu_supports("avx2"))
        wide(v, 5);
    return 0;
}
#else
int main() { return 0; }
#endif
