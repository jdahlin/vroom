/* cxx-run-requires: cpu=x86_64, os!=windows, feature=avx512bw, feature=avx512dq, feature=avx512vl, feature=avx512vbmi, feature=avx512vbmi2, feature=bmi2 */
/* cxx-run-flags: -mavx512f -mavx512bw -mavx512dq -mavx512vl -mavx512vbmi -mavx512vbmi2 -mbmi2 */
// The AVX-512 builtins that take or make a mask, and those of three operands, against loops over the lanes: each
// is one instruction on registers, its mask in a general register.
#include <immintrin.h>
#include <stdint.h>
#include <string.h>

template <class T> struct Lanes {
    static constexpr int count = 64 / sizeof(T);
    T at[count];
    Lanes() = default;
    explicit Lanes(__m512i v) { memcpy(at, &v, 64); }
    __m512i vector() const
    {
        __m512i v;
        memcpy(&v, at, 64);
        return v;
    }
    bool operator==(const Lanes &o) const { return !memcmp(at, o.at, 64); }
};

static uint64_t state = 88172645463325252u;
static uint64_t next()
{
    state ^= state << 13;
    state ^= state >> 7;
    return state ^= state << 17;
}
template <class T> static Lanes<T> random_lanes(bool close)
{
    Lanes<T> made;
    for (T &lane : made.at) {
        lane = static_cast<T>(next());
        if (close) /* (so that some lanes are equal) */
            lane &= 3;
    }
    return made;
}

static int failures;
static void check(bool right)
{
    if (!right)
        failures++;
}

template <class T, class Holds>
static uint64_t mask_where(const Lanes<T> &x, const Lanes<T> &y, uint64_t among, Holds holds)
{
    uint64_t mask = 0;
    for (int i = 0; i < Lanes<T>::count; i++)
        if (holds(x.at[i], y.at[i]))
            mask |= uint64_t{1} << i;
    return mask & among;
}

template <class T> static Lanes<T> compressed(const Lanes<T> &from, const Lanes<T> &rest, uint64_t mask)
{
    Lanes<T> made = rest;
    int to = 0;
    for (int i = 0; i < Lanes<T>::count; i++)
        if (mask >> i & 1)
            made.at[to++] = from.at[i];
    return made;
}
template <class T> static Lanes<T> expanded(const Lanes<T> &from, const Lanes<T> &rest, uint64_t mask)
{
    Lanes<T> made = rest;
    int next_lane = 0;
    for (int i = 0; i < Lanes<T>::count; i++)
        if (mask >> i & 1)
            made.at[i] = from.at[next_lane++];
    return made;
}
template <class T> static Lanes<T> chosen(const Lanes<T> &set, const Lanes<T> &clear, uint64_t mask)
{
    Lanes<T> made = clear;
    for (int i = 0; i < Lanes<T>::count; i++)
        if (mask >> i & 1)
            made.at[i] = set.at[i];
    return made;
}
template <class T> static Lanes<T> picked(const Lanes<T> &low, const Lanes<T> &index, const Lanes<T> &high)
{
    Lanes<T> made;
    for (int i = 0; i < Lanes<T>::count; i++) {
        const int from = static_cast<int>(index.at[i] & (2 * Lanes<T>::count - 1));
        made.at[i] = from < Lanes<T>::count ? low.at[from] : high.at[from - Lanes<T>::count];
    }
    return made;
}

#define CHECK_WIDTH(T, S, bits, w)                                                                                     \
    template <> void width<T>(bool close)                                                                              \
    {                                                                                                                  \
        const Lanes<T> x = random_lanes<T>(close), y = random_lanes<T>(close), z = random_lanes<T>(close);             \
        const uint64_t all = ~uint64_t{0} >> (64 - Lanes<T>::count);              \
        const uint64_t among = next() & all;                                                                           \
        const auto m = static_cast<__mmask##w>(among);                                                                 \
        const __m512i a = x.vector(), b = y.vector(), c = z.vector();                                                  \
        check(_mm512_cmplt_epu##bits##_mask(a, b) == mask_where(x, y, all, [](T l, T r) { return l < r; }));           \
        check(_mm512_cmpge_epi##bits##_mask(a, b) == mask_where(x, y, all, [](T l, T r) { return S(l) >= S(r); }));    \
        check(_mm512_cmpeq_epi##bits##_mask(a, b) == mask_where(x, y, all, [](T l, T r) { return l == r; }));          \
        check(_mm512_mask_cmpneq_epu##bits##_mask(m, a, b) ==                                                          \
              mask_where(x, y, among, [](T l, T r) { return l != r; }));                                               \
        check(_mm512_mask_cmpgt_epi##bits##_mask(m, a, b) ==                                                           \
              mask_where(x, y, among, [](T l, T r) { return S(l) > S(r); }));                                          \
        check(_mm512_movepi##bits##_mask(a) == mask_where(x, y, all, [](T l, T) { return S(l) < 0; }));                \
        check(Lanes<T>(_mm512_mask_blend_epi##bits(m, a, b)) == chosen(y, x, among));                                  \
        check(Lanes<T>(_mm512_mask_compress_epi##bits(b, m, a)) == compressed(x, y, among));                           \
        check(Lanes<T>(_mm512_maskz_compress_epi##bits(m, a)) == compressed(x, Lanes<T>(_mm512_setzero_si512()), among)); \
        check(Lanes<T>(_mm512_mask_expand_epi##bits(b, m, a)) == expanded(x, y, among));                               \
        check(Lanes<T>(_mm512_permutex2var_epi##bits(a, b, c)) == picked(x, y, z));                                    \
        /* (each operand as the one written over) */                                                                   \
        __m512i again = _mm512_mask_compress_epi##bits(a, m, a);                                                       \
        again = _mm512_mask_expand_epi##bits(again, m, again);                                                         \
        const Lanes<T> once = compressed(x, x, among);                                                                 \
        check(Lanes<T>(again) == expanded(once, once, among));                                                         \
    }

template <class T> void width(bool close);
CHECK_WIDTH(uint8_t, int8_t, 8, 64)
CHECK_WIDTH(uint16_t, int16_t, 16, 32)
CHECK_WIDTH(uint32_t, int32_t, 32, 16)
CHECK_WIDTH(uint64_t, int64_t, 64, 8)

template <int table> static void ternary()
{
    const Lanes<uint64_t> x = random_lanes<uint64_t>(false), y = random_lanes<uint64_t>(false),
                          z = random_lanes<uint64_t>(false);
    Lanes<uint64_t> wanted{};
    for (int i = 0; i < 8; i++) {
        wanted.at[i] = 0;
        for (int bit = 0; bit < 64; bit++) {
            const int row = static_cast<int>((x.at[i] >> bit & 1) << 2 | (y.at[i] >> bit & 1) << 1 | (z.at[i] >> bit & 1));
            wanted.at[i] |= uint64_t(table >> row & 1) << bit;
        }
    }
    check(Lanes<uint64_t>(_mm512_ternarylogic_epi32(x.vector(), y.vector(), z.vector(), table)) == wanted);
    check(Lanes<uint64_t>(_mm512_ternarylogic_epi64(x.vector(), y.vector(), z.vector(), table)) == wanted);
}

static void lanes()
{
    const Lanes<uint8_t> x = random_lanes<uint8_t>(false), y = random_lanes<uint8_t>(false);
    const __m512i a = x.vector(), b = y.vector();
    uint8_t part[16];
    const __m128i third = _mm512_extracti32x4_epi32(a, 2);
    memcpy(part, &third, 16);
    check(!memcmp(part, x.at + 32, 16));
    Lanes<uint8_t> wanted;
    for (int i = 0; i < 64; i++)
        wanted.at[i] = i + 12 < 64 ? y.at[i + 12] : x.at[i + 12 - 64];
    check(Lanes<uint8_t>(_mm512_alignr_epi32(a, b, 3)) == wanted);
    for (int i = 0; i < 64; i++) {
        const int from = i % 16 + 5;
        wanted.at[i] = from < 16 ? y.at[i / 16 * 16 + from] : x.at[i / 16 * 16 + from - 16];
    }
    check(Lanes<uint8_t>(_mm512_alignr_epi8(a, b, 5)) == wanted);
    for (int i = 0; i < 64; i++)
        wanted.at[i] = y.at[x.at[i] & 63];
    check(Lanes<uint8_t>(_mm512_permutexvar_epi8(a, b)) == wanted);
    const Lanes<uint16_t> high(a), low(b);
    Lanes<uint16_t> shifted;
    for (int i = 0; i < 32; i++)
        shifted.at[i] = static_cast<uint16_t>((uint32_t(high.at[i]) << 16 | low.at[i]) >> (16 - 6));
    check(Lanes<uint16_t>(_mm512_shldi_epi16(a, b, 6)) == shifted);
}

template <class M> static void masks(M x, M y, int width)
{
    const uint64_t all = ~uint64_t{0} >> (64 - width);
    const uint64_t l = x, r = y;
    if constexpr (sizeof(M) == 8) {
        check(_kshiftli_mask64(x, 5) == (l << 5 & all) && _kshiftri_mask64(x, 63) == l >> 63);
        check(_kshiftli_mask64(x, 64) == 0);
        check(_knot_mask64(x) == (~l & all) && _kandn_mask64(x, y) == (~l & r));
        check(_kortestz_mask64_u8(x, y) == ((l | r) == 0) && _kortestc_mask64_u8(x, y) == ((l | r) == all));
        check(_ktestc_mask64_u8(x, y) == ((~l & r) == 0) && _kxnor_mask64(x, y) == (~(l ^ r) & all));
    } else if constexpr (sizeof(M) == 4) {
        check(_kshiftli_mask32(x, 5) == (l << 5 & all) && _kshiftri_mask32(x, 31) == l >> 31);
        check(_knot_mask32(x) == (~l & all) && _kadd_mask32(x, y) == ((l + r) & all));
        check(_kortestc_mask32_u8(x, y) == ((l | r) == all) && _ktestz_mask32_u8(x, y) == ((l & r) == 0));
    } else if constexpr (sizeof(M) == 2) {
        check(_kshiftli_mask16(x, 5) == (l << 5 & all) && _kshiftri_mask16(x, 3) == l >> 3);
        check(_kshiftri_mask16(x, 16) == 0 && _knot_mask16(x) == (~l & all));
        check(_kortestc_mask16_u8(x, y) == ((l | r) == all) && _kxnor_mask16(x, y) == (~(l ^ r) & all));
    } else {
        check(_kshiftli_mask8(x, 5) == (l << 5 & all) && _knot_mask8(x) == (~l & all));
        check(_kortestz_mask8_u8(x, y) == ((l | r) == 0) && _kadd_mask8(x, y) == ((l + r) & all));
    }
}

int main()
{
    for (int round = 0; round < 40; round++) {
        width<uint8_t>(round & 1);
        width<uint16_t>(round & 1);
        width<uint32_t>(round & 1);
        width<uint64_t>(round & 1);
        ternary<0x6a>();
        ternary<0xfe>();
        ternary<0x01>();
        ternary<0xe4>();
        lanes();
        const uint64_t x = next(), y = round % 3 ? next() : ~x;
        masks<__mmask64>(x, y, 64);
        masks<__mmask32>(static_cast<__mmask32>(x), static_cast<__mmask32>(y), 32);
        masks<__mmask16>(static_cast<__mmask16>(x), static_cast<__mmask16>(y), 16);
        masks<__mmask8>(static_cast<__mmask8>(x), static_cast<__mmask8>(y), 8);
        masks<__mmask64>(0, 0, 64);
        const uint32_t count = round * 7 % 80;
        check(_bzhi_u64(x, count) == (count >= 64 ? x : x & ((uint64_t{1} << count) - 1)));
        check(_pdep_u64(_pext_u64(x, y), y) == (x & y));
    }
    return failures != 0;
}
