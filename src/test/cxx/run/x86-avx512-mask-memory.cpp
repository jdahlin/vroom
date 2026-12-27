/* AVX-512's masked loads and stores, compressstore and expandload are X86MaskLoad and X86MaskStore; the lanes a mask
   leaves out are neither read nor written. Bytes widened to dwords. */
/* cxx-run-flags: -std=c++20 -mavx512f -mavx512bw -mavx512vl -mavx512vbmi2 */
/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw, feature=avx512vl, feature=avx512vbmi2 */
#include <immintrin.h>
#include <stdint.h>
#include <string.h>

static int failures;

template <typename T, unsigned N> static void fill(T (&x)[N], unsigned seed)
{
    for (unsigned i = 0; i < N; i++)
        x[i] = static_cast<T>((i + 1) * 0x9e3779b97f4a7c15u * seed >> 7);
}

template <typename T, unsigned N> static void same(const T (&x)[N], const T (&y)[N])
{
    if (memcmp(x, y, sizeof x) != 0)
        failures++;
}

/* each form against a loop, for one mask; read and write are the lambdas of a lane type and width */
template <typename T, unsigned N, typename Load, typename Zeroed, typename Store>
[[gnu::noinline]] static void check(uint64_t mask, Load load, Zeroed zeroed, Store store)
{
    T memory[N + 2], others[N], got[N], want[N];
    fill(memory, 3);
    fill(others, 5);
    load(got, others, mask, memory + 1);
    for (unsigned i = 0; i < N; i++)
        want[i] = mask >> i & 1 ? memory[i + 1] : others[i];
    same(got, want);
    zeroed(got, mask, memory + 1);
    for (unsigned i = 0; i < N; i++)
        want[i] = mask >> i & 1 ? memory[i + 1] : T{};
    same(got, want);
    T to[N + 2], expected[N + 2];
    memcpy(to, memory, sizeof to);
    memcpy(expected, memory, sizeof to);
    store(to + 1, mask, others);
    for (unsigned i = 0; i < N; i++)
        if (mask >> i & 1)
            expected[i + 1] = others[i];
    same(to, expected);
}

#define CHECK(T, N, V, MASK, SUFFIX, READ, WRITE, PREFIX)                                                             \
    check<T, N>(                                                                                                      \
        mask,                                                                                                         \
        [](T *out, const T *others, uint64_t m, const T *p) {                                                         \
            WRITE(out, PREFIX##_mask_loadu_##SUFFIX(READ(others), static_cast<MASK>(m), p));                          \
        },                                                                                                            \
        [](T *out, uint64_t m, const T *p) { WRITE(out, PREFIX##_maskz_loadu_##SUFFIX(static_cast<MASK>(m), p)); },   \
        [](T *p, uint64_t m, const T *from) { PREFIX##_mask_storeu_##SUFFIX(p, static_cast<MASK>(m), READ(from)); })

[[gnu::noinline]] static void widths(uint64_t mask)
{
    CHECK(uint8_t, 64, __m512i, __mmask64, epi8, _mm512_loadu_si512, _mm512_storeu_si512, _mm512);
    CHECK(uint16_t, 32, __m512i, __mmask32, epi16, _mm512_loadu_si512, _mm512_storeu_si512, _mm512);
    CHECK(uint32_t, 16, __m512i, __mmask16, epi32, _mm512_loadu_si512, _mm512_storeu_si512, _mm512);
    CHECK(uint64_t, 8, __m512i, __mmask8, epi64, _mm512_loadu_si512, _mm512_storeu_si512, _mm512);
    CHECK(float, 16, __m512, __mmask16, ps, _mm512_loadu_ps, _mm512_storeu_ps, _mm512);
    CHECK(double, 8, __m512d, __mmask8, pd, _mm512_loadu_pd, _mm512_storeu_pd, _mm512);
    CHECK(uint8_t, 32, __m256i, __mmask32, epi8, _mm256_loadu_epi8, _mm256_storeu_epi8, _mm256);
    CHECK(uint32_t, 8, __m256i, __mmask8, epi32, _mm256_loadu_epi32, _mm256_storeu_epi32, _mm256);
    CHECK(uint8_t, 16, __m128i, __mmask16, epi8, _mm_loadu_epi8, _mm_storeu_epi8, _mm);
    CHECK(uint16_t, 8, __m128i, __mmask8, epi16, _mm_loadu_epi16, _mm_storeu_epi16, _mm);
}

[[gnu::noinline]] static void moved(uint64_t mask)
{
    uint16_t from[32], to[34], want[34];
    fill(from, 7);
    fill(to, 9);
    memcpy(want, to, sizeof to);
    _mm512_mask_compressstoreu_epi16(to + 1, static_cast<__mmask32>(mask), _mm512_loadu_si512(from));
    unsigned count = 0;
    for (unsigned i = 0; i < 32; i++)
        if (mask >> i & 1)
            want[++count] = from[i];
    same(to, want);
    uint32_t packed[16], others[16], got[16], expected[16];
    fill(packed, 11);
    fill(others, 13);
    _mm512_storeu_si512(got, _mm512_mask_expandloadu_epi32(_mm512_loadu_si512(others), static_cast<__mmask16>(mask),
                                                           packed));
    count = 0;
    for (unsigned i = 0; i < 16; i++)
        expected[i] = mask >> i & 1 ? packed[count++] : others[i];
    same(got, expected);
}

/* what the store writes is read again, and what it leaves out is what was stored before it */
[[gnu::noinline]] static uint32_t through_a_local(uint32_t x, __mmask16 mask)
{
    alignas(64) uint32_t held[16];
    for (uint32_t &h : held)
        h = x;
    _mm512_mask_store_epi32(held, mask, _mm512_set1_epi32(100));
    held[0] += 1;
    _mm512_mask_storeu_epi32(held, 2, _mm512_set1_epi32(7));
    return held[0] * 1000000 + held[1] * 1000 + held[15];
}

[[gnu::noinline]] static void widened()
{
    uint8_t from[16];
    uint32_t zero[16];
    int32_t sign[16];
    fill(from, 21);
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i *>(from));
    _mm512_storeu_si512(zero, _mm512_cvtepu8_epi32(v));
    _mm512_storeu_si512(sign, _mm512_cvtepi8_epi32(v));
    for (unsigned i = 0; i < 16; i++)
        if (zero[i] != from[i] || sign[i] != static_cast<int8_t>(from[i]))
            failures++;
}

int main()
{
    const uint64_t masks[] = {uint64_t{0}, ~uint64_t{0}, uint64_t{1}, uint64_t{0xa5a5c3f00f3c9669}, uint64_t{1} << 63};
    for (uint64_t mask : masks) {
        widths(mask);
        moved(mask);
    }
    if (through_a_local(5, 0x8001) != 101007100 || through_a_local(5, 0) != 6007005)
        failures++;
    widened();
    return failures;
}
