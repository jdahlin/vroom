/*
 * simd-search.h: OPTIMIZATION: the lexer's searches over physical characters,
 * 16 (NEON, SSE2), 32 (AVX2) or 64 (AVX-512BW) at a time, after the old lexer's
 * (frontend/lex/lex.cpp: lex_comment_end_find, lex_line_end_find, ...).
 * Each returns the first position at or after `at` holding one of the bytes
 * it stops at; what to do there is left to the scalar code of the subclause
 * that calls it, so a search may stop early (a byte the scalar code only
 * passes over) but never late.  Every search stops at a NUL byte: a source
 * file is followed by 64 of them (source_file), and a load starts at or
 * before the first, so none goes past them; a NUL inside the file is the
 * scalar code's to look at.  The scalar versions are the definitions.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_LEXER_SIMD_SEARCH_H
#define VCC_FRONTEND_CPLUSPLUS_LEXER_SIMD_SEARCH_H

#include <stdint.h>

#include <bit>

// NOLINTBEGIN(cppcoreguidelines-macro-usage): #if tests them
#if defined(__ARM_NEON)
#include <arm_neon.h>
#define CPLUSPLUS_LEX_NEON 1
#elif defined(__AVX512BW__)
#include <immintrin.h>
#define CPLUSPLUS_LEX_AVX512 1
#elif defined(__AVX2__)
#include <immintrin.h>
#define CPLUSPLUS_LEX_AVX2 1
#elif defined(__SSE2__)
#include <emmintrin.h>
#define CPLUSPLUS_LEX_SSE2 1
#endif
#ifndef CPLUSPLUS_LEX_NEON
#define CPLUSPLUS_LEX_NEON 0
#endif
#ifndef CPLUSPLUS_LEX_AVX512
#define CPLUSPLUS_LEX_AVX512 0
#endif
#ifndef CPLUSPLUS_LEX_AVX2
#define CPLUSPLUS_LEX_AVX2 0
#endif
#ifndef CPLUSPLUS_LEX_SSE2
#define CPLUSPLUS_LEX_SSE2 0
#endif
// NOLINTEND(cppcoreguidelines-macro-usage)

namespace cplusplus
{

/* which bytes a search stops at */
enum class LexStop : uint8_t {
    LineComment,  /* \n \r \ ? NUL: the end of a // comment, a splice,
                      a trigraph */
    BlockComment, /* * / \ ? NUL */
    LineEnd,      /* \n \r NUL */
    Identifier,   /* anything but A-Z a-z 0-9 _ */
    Blank,        /* anything but a space or a horizontal tab */
};

inline bool lex_stops_at(LexStop kind, unsigned char c)
{
    switch (kind) {
    case LexStop::LineComment:
        return c == '\n' || c == '\r' || c == '\\' || c == '?' || !c;
    case LexStop::BlockComment:
        return c == '*' || c == '/' || c == '\\' || c == '?' || !c;
    case LexStop::LineEnd:
        return c == '\n' || c == '\r' || !c;
    case LexStop::Identifier:
        return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '_');
    case LexStop::Blank:
        return c != ' ' && c != '\t';
    }
    return true;
}

inline uint32_t lex_search_scalar(LexStop kind, const unsigned char *p,
                                  uint32_t at)
{
    while (!lex_stops_at(kind, p[at]))
        at++;
    return at;
}

#if CPLUSPLUS_LEX_NEON
/* a byte mask (0xff where a byte stops) as 4 bits per byte */
inline uint64_t lex_neon_nibbles(uint8x16_t m)
{
    return vget_lane_u64(
        vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(m), 4)), 0);
}

inline uint8x16_t lex_neon_stops(LexStop kind, uint8x16_t v)
{
    switch (kind) {
    case LexStop::LineComment:
        return vorrq_u8(vorrq_u8(vceqq_u8(v, vdupq_n_u8('\n')),
                                 vceqq_u8(v, vdupq_n_u8('\r'))),
                        vorrq_u8(vorrq_u8(vceqq_u8(v, vdupq_n_u8('\\')),
                                          vceqq_u8(v, vdupq_n_u8('?'))),
                                 vceqzq_u8(v)));
    case LexStop::BlockComment:
        return vorrq_u8(vorrq_u8(vceqq_u8(v, vdupq_n_u8('*')),
                                 vceqq_u8(v, vdupq_n_u8('/'))),
                        vorrq_u8(vorrq_u8(vceqq_u8(v, vdupq_n_u8('\\')),
                                          vceqq_u8(v, vdupq_n_u8('?'))),
                                 vceqzq_u8(v)));
    case LexStop::LineEnd:
        return vorrq_u8(vorrq_u8(vceqq_u8(v, vdupq_n_u8('\n')),
                                 vceqq_u8(v, vdupq_n_u8('\r'))),
                        vceqzq_u8(v));
    case LexStop::Identifier: {
        uint8x16_t lower = vorrq_u8(v, vdupq_n_u8(0x20));
        uint8x16_t letter =
            vcltq_u8(vsubq_u8(lower, vdupq_n_u8('a')), vdupq_n_u8(26));
        uint8x16_t digit =
            vcltq_u8(vsubq_u8(v, vdupq_n_u8('0')), vdupq_n_u8(10));
        uint8x16_t underscore = vceqq_u8(v, vdupq_n_u8('_'));
        return vmvnq_u8(vorrq_u8(vorrq_u8(letter, digit), underscore));
    }
    case LexStop::Blank:
        return vmvnq_u8(vorrq_u8(vceqq_u8(v, vdupq_n_u8(' ')),
                                 vceqq_u8(v, vdupq_n_u8('\t'))));
    }
    return vdupq_n_u8(0xff);
}

inline uint32_t lex_search(LexStop kind, const unsigned char *p, uint32_t at)
{
    for (;; at += 16) {
        uint64_t m = lex_neon_nibbles(lex_neon_stops(kind, vld1q_u8(p + at)));
        if (m)
            return at + static_cast<uint32_t>(std::countr_zero(m)) / 4;
    }
}
#elif CPLUSPLUS_LEX_AVX512
/* the bytes a search stops at, one bit per byte: compares write masks */
inline uint64_t lex_avx512_stops(LexStop kind, __m512i v)
{
    auto eq = [v](char c) {
        return _mm512_cmpeq_epi8_mask(v, _mm512_set1_epi8(c));
    };
    switch (kind) {
    case LexStop::LineComment:
        return eq('\n') | eq('\r') | eq('\\') | eq('?') | eq(0);
    case LexStop::BlockComment:
        return eq('*') | eq('/') | eq('\\') | eq('?') | eq(0);
    case LexStop::LineEnd:
        return eq('\n') | eq('\r') | eq(0);
    case LexStop::Identifier: {
        __m512i lower = _mm512_or_si512(v, _mm512_set1_epi8(0x20));
        uint64_t letter = _mm512_cmplt_epu8_mask(
            _mm512_sub_epi8(lower, _mm512_set1_epi8('a')),
            _mm512_set1_epi8(26));
        uint64_t digit = _mm512_cmplt_epu8_mask(
            _mm512_sub_epi8(v, _mm512_set1_epi8('0')), _mm512_set1_epi8(10));
        return ~(letter | digit | eq('_'));
    }
    case LexStop::Blank:
        return ~(eq(' ') | eq('\t'));
    }
    return ~uint64_t{0};
}

inline uint32_t lex_search(LexStop kind, const unsigned char *p, uint32_t at)
{
    for (;; at += 64) {
        uint64_t m = lex_avx512_stops(kind, _mm512_loadu_si512(p + at));
        if (m)
            return at + static_cast<uint32_t>(std::countr_zero(m));
    }
}
#elif CPLUSPLUS_LEX_AVX2 || CPLUSPLUS_LEX_SSE2
#if CPLUSPLUS_LEX_AVX2
typedef __m256i LexVector;
inline constexpr uint32_t lex_vector_bytes = 32;
inline LexVector lex_set1(int c)
{
    return _mm256_set1_epi8(static_cast<char>(c));
}
inline LexVector lex_eq(LexVector a, LexVector b)
{
    return _mm256_cmpeq_epi8(a, b);
}
inline LexVector lex_or(LexVector a, LexVector b)
{
    return _mm256_or_si256(a, b);
}
inline LexVector lex_sub(LexVector a, LexVector b)
{
    return _mm256_sub_epi8(a, b);
}
inline LexVector lex_min(LexVector a, LexVector b)
{
    return _mm256_min_epu8(a, b);
}
inline LexVector lex_load(const unsigned char *p)
{
    return _mm256_loadu_si256(
        static_cast<const LexVector *>(static_cast<const void *>(p)));
}
inline uint32_t lex_mask(LexVector m)
{
    return static_cast<uint32_t>(_mm256_movemask_epi8(m));
}
/* an unaligned load */
#else
using LexVector = __m128i;
inline constexpr uint32_t lex_vector_bytes = 16;
inline LexVector lex_set1(int c)
{
    return _mm_set1_epi8(static_cast<char>(c));
}
inline LexVector lex_eq(LexVector a, LexVector b)
{
    return _mm_cmpeq_epi8(a, b);
}
inline LexVector lex_or(LexVector a, LexVector b)
{
    return _mm_or_si128(a, b);
}
inline LexVector lex_sub(LexVector a, LexVector b)
{
    return _mm_sub_epi8(a, b);
}
inline LexVector lex_min(LexVector a, LexVector b)
{
    return _mm_min_epu8(a, b);
}
inline LexVector lex_load(const unsigned char *p)
{
    return _mm_loadu_si128(
        static_cast<const LexVector *>(static_cast<const void *>(p)));
}
inline uint32_t lex_mask(LexVector m)
{
    return static_cast<uint32_t>(_mm_movemask_epi8(m));
}
/* an unaligned load */
#endif

/* the bytes a search stops at, as a bit mask (identifier and blank: the
   bytes it does not stop at, inverted by the caller) */
inline uint32_t lex_x86_stops(LexStop kind, LexVector v)
{
    LexVector zero = lex_set1(0);
    switch (kind) {
    case LexStop::LineComment:
        return lex_mask(lex_or(
            lex_or(lex_eq(v, lex_set1('\n')), lex_eq(v, lex_set1('\r'))),
            lex_or(lex_or(lex_eq(v, lex_set1('\\')), lex_eq(v, lex_set1('?'))),
                   lex_eq(v, zero))));
    case LexStop::BlockComment:
        return lex_mask(lex_or(
            lex_or(lex_eq(v, lex_set1('*')), lex_eq(v, lex_set1('/'))),
            lex_or(lex_or(lex_eq(v, lex_set1('\\')), lex_eq(v, lex_set1('?'))),
                   lex_eq(v, zero))));
    case LexStop::LineEnd:
        return lex_mask(
            lex_or(lex_or(lex_eq(v, lex_set1('\n')), lex_eq(v, lex_set1('\r'))),
                   lex_eq(v, zero)));
    case LexStop::Identifier: {
        LexVector lower = lex_or(v, lex_set1(0x20));
        LexVector letter = lex_sub(lower, lex_set1('a'));
        LexVector digit = lex_sub(v, lex_set1('0'));
        /* Unsigned offsets in range are unchanged by clamping. */
        LexVector letters = lex_eq(lex_min(letter, lex_set1(25)), letter);
        LexVector digits = lex_eq(lex_min(digit, lex_set1(9)), digit);
        LexVector in =
            lex_or(lex_or(letters, digits), lex_eq(v, lex_set1('_')));
        return ~lex_mask(in);
    }
    case LexStop::Blank:
        return ~lex_mask(
            lex_or(lex_eq(v, lex_set1(' ')), lex_eq(v, lex_set1('\t'))));
    }
    return ~uint32_t{0};
}

inline uint32_t lex_search(LexStop kind, const unsigned char *p, uint32_t at)
{
    for (;; at += lex_vector_bytes) {
        uint32_t m = lex_x86_stops(kind, lex_load(p + at));
        if (lex_vector_bytes == 16)
            m &= 0xffff;
        if (m)
            return at + static_cast<uint32_t>(std::countr_zero(m));
    }
}
#else
inline uint32_t lex_search(LexStop kind, const unsigned char *p, uint32_t at)
{
    return lex_search_scalar(kind, p, at);
}
#endif

} // namespace cplusplus

#endif
