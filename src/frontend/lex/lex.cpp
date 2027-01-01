/*
 * vcc lexer, see lex.h.
 */
#include "common/format.h"
#include "frontend/lex/character-names.h"
#include "port/clock.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <bit>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#if defined(__x86_64__) && !defined(VLEX_SCALAR)
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): #ifdef tests it
#define LEX_X86_SIMD 1
#include "port/memory.h"
#include "common/attributes.h"
#include "common/startup.h"
#include "port/x86native.h"
#endif
#include <errno.h>
#include "common/asan.h"
#include "common/scoped-cleanup.h"
#include "port/fd.h"
#include "common/fail.h"
#include "port/reserve.h"
#include "port/sync.h"
#include <atomic>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <time.h>

#include "port/intern.h"
#include "common/region.h"
#include "frontend/lex/lex.h"

namespace lex
{

static constexpr std::array<const char *, lex::LexTokenKindCount>
    token_kind_names = {
        "eof",
        "raw_identifier",
        "numeric_constant",
        "char_constant",
        "wide_char_constant",
        "utf8_char_constant",
        "utf16_char_constant",
        "utf32_char_constant",
        "string_literal",
        "wide_string_literal",
        "utf8_string_literal",
        "utf16_string_literal",
        "utf32_string_literal",
        "unknown",
        "l_square",
        "r_square",
        "l_paren",
        "r_paren",
        "l_brace",
        "r_brace",
        "period",
        "ellipsis",
        "amp",
        "ampamp",
        "ampequal",
        "star",
        "starequal",
        "plus",
        "plusplus",
        "plusequal",
        "minus",
        "arrow",
        "minusminus",
        "minusequal",
        "tilde",
        "exclaim",
        "exclaimequal",
        "slash",
        "slashequal",
        "percent",
        "percentequal",
        "less",
        "lessless",
        "lessequal",
        "lesslessequal",
        "greater",
        "greatergreater",
        "greaterequal",
        "greatergreaterequal",
        "caret",
        "caretequal",
        "pipe",
        "pipepipe",
        "pipeequal",
        "question",
        "colon",
        "coloncolon",
        "semi",
        "equal",
        "equalequal",
        "comma",
        "hash",
        "hashhash",
};

const char *token_name(int kind)
{
    if (kind >= 0 && kind < lex::LexTokenKindCount) {
        return lex::token_kind_names[static_cast<size_t>(kind)];
    }
    return "?";
}

/* ---- pass 1: SIMD classification into bitmasks ---------------------- */

/*
 * Byte classes by nibble lookup: class = lo[c & 15] & hi[c >> 4].
 *   bit 0  hi 4,6  lo 1-f   A-O a-o
 *   bit 1  hi 5,7  lo 0-a   P-Z p-z
 *   bit 2  hi 3    lo 0-9   0-9
 *   bit 3  hi 5    lo f     _
 *   bit 4  hi 2    lo 4,e   $ .  ('.' is in the ID mask, and in P: see fast)
 *   bit 5  hi 2    lo 0     space
 *   bit 6  hi 0    lo 9,b,c tab vt ff
 *   bit 7  hi 0    lo a,d   newline, carriage return
 */
#ifdef LEX_X86_SIMD
#ifdef __cplusplus
#define LEX_TABLE extern "C" VHIDDEN
#else
#define LEX_TABLE VHIDDEN
#endif
/* a definition of a table declared below: the declaration gives C linkage */
#define LEX_TABLE_ZEROED VHIDDEN
#else
#define LEX_TABLE static
#define LEX_TABLE_ZEROED static
#endif
#ifdef LEX_X86_SIMD
/* x86-simd.S reads these */
#ifdef __cplusplus
extern "C" {
#endif
extern const uint8_t lex_low_nibble_table[16], lex_high_nibble_table[16];
extern uint8_t lex_structure_table[128], lex_group_table[64];
#ifdef __cplusplus
}
#endif
#endif
// NOLINTNEXTLINE(modernize-avoid-c-arrays): x86-simd.S reads it
LEX_TABLE const uint8_t lex_low_nibble_table[16] = {
    0x26, 0x07, 0x07, 0x07, 0x17, 0x07, 0x07, 0x07,
    0x07, 0x47, 0x83, 0x41, 0x41, 0x81, 0x11, 0x09,
};
// NOLINTNEXTLINE(modernize-avoid-c-arrays): x86-simd.S reads it
LEX_TABLE const uint8_t lex_high_nibble_table[16] = {
    0xc0, 0x00, 0x30, 0x04, 0x01, 0x0a, 0x01, 0x02,
};

/*
 * Structural tables, indexed by byte (punctuation is ASCII):
 *   ttab[c]  bit 0  may double (&& || ++ -- ## :: << >>)
 *            bit 1  may take '=' (&= |= += -= *= ^= == != <= >= %= /=)
 *            bit 2  may take '>' (-> :> %>)
 *            bit 3  may take ':' or '%' (<: <%)
 *            bit 4  punctuator or '.'
 *            bit 6  '/', '%' or '.': with '/', '*', ':', '%' or '.' left
 *                   to the handlers (comments, digraphs, "..", and the
 *                   rare "%/", "/:", "./", "/." too)
 *            bit 7  needs a handler: quotes, '\\', control, '@', '`'
 *   gtab[c]  bit 1 '=', bit 2 '>', bit 3 ':' or '%', bit 6 '/', '*', ':',
 *            '%' or '.', bit 7 '+' or '-'
 * Masks whose property is in bit 7 go to lex_mask_pack() as they are.
 */
// NOLINTNEXTLINE(modernize-avoid-c-arrays): x86-simd.S reads it
LEX_TABLE_ZEROED uint8_t lex_structure_table[128], lex_group_table[64];
static std::array<uint8_t, 128> class_table; /* cltab: the byte classes above */

static void structure_tables_init()
{
    for (int c = 0; c < 128; c++) {
        uint8_t t = 0;

        if (c && strchr("&|+-#:<>", c))
            t |= 1;
        if (c && strchr("&|+-*^=!<>%/", c))
            t |= 2;
        if (c && strchr("-:%", c))
            t |= 4;
        if (c == '<')
            t |= 8;
        if (c && strchr("[](){}~?;,&|+-*^=!#:<>%/.", c))
            t |= 16;
        if (c == '"' || c == '\'' || c == '\\' || c == '@' || c == '`' ||
            c == 0x7f || (c < 0x20 && !strchr(" \t\v\f\n\r", c)) || c == 0)
            t |= 128;
        if (c == '/' || c == '%' || c == '.')
            t |= 64;
        lex_structure_table[c] = t;
    }
    for (int c = 0; c < 128; c++)
        lex::class_table[static_cast<size_t>(c)] =
            lex_low_nibble_table[c & 15] & lex_high_nibble_table[c >> 4];
    lex_group_table['='] = 2;
    lex_group_table['>'] = 4;
    lex_group_table[':'] = lex_group_table['%'] = 8 | 64;
    lex_group_table['/'] = lex_group_table['*'] = lex_group_table['.'] = 64;
    lex_group_table['+'] = lex_group_table['-'] = 128;
}

} // namespace lex
#include "masks.h"
#include "port/cpu.h"
#include "common/bytes.h"
namespace lex
{

#ifdef __ARM_NEON
/*
 * 64 byte masks to a 64-bit mask, for vectors loaded with vld4q (only bit
 * 7 of each byte counts):
 * a[k] lane j is byte 4j + k, which the shift-insert chain puts at bit
 * 4j + k.  Five instructions instead of the eight of a pairwise-add tree.
 */
static inline uint64_t lex_mask_pack(uint8x16_t a0, uint8x16_t a1,
                                     uint8x16_t a2, uint8x16_t a3)
{
    uint8x16_t t0 = vsriq_n_u8(a1, a0, 1), t1 = vsriq_n_u8(a3, a2, 1);
    uint8x16_t t2 = vsriq_n_u8(t1, t0, 2), t3 = vsriq_n_u8(t2, t2, 4);

    return vget_lane_u64(
        vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(t3), 4)), 0);
}

/*
 * Per 64-byte block, bit i of each mask describes byte i:
 *   ID    identifier character or '.'  WS   whitespace incl. newlines
 *   NL    \n or \r                   DIG  digit
 *   P     punctuator character or '.'
 *   PAIR  bytes i, i+1 form a two-character punctuator
 *   X     the structural pass stops here: literal, comment, splice, UCN,
 *         non-ASCII, NUL, stray character
 *   NS    the next byte is + or - (maybe a sign inside a pp-number)
 * Blocks [from, to) of the file at s.
 */
static void lex_bytes_classify(const uint8_t *s, size_t from, size_t to,
                               uint64_t **m)
{
    const uint8x16_t mid = vdupq_n_u8(0x1f), mdg = vdupq_n_u8(0x04);
    const uint8x16_t mws = vdupq_n_u8(0xe0);
    const uint8x16_t k64 = vdupq_n_u8(64);
    const uint8x16_t b16 = vdupq_n_u8(16);
    const uint8x16_t pairb = vdupq_n_u8(0x0e);

    for (size_t b = from; b < to; b++) {
        const uint8_t *q = s + 64 * b;
        const uint8x16x4_t v = vld4q_u8(q);
        std::array<uint8x16_t, 4> vn;
        std::array<uint8x16_t, 4> t;
        std::array<uint8x16_t, 4> gn;
        std::array<uint8x16_t, 4> tg;
        std::array<uint8x16_t, 4> c;
        std::array<uint8x16_t, 4> r;

        /* the next byte of each lane */
        vn[0] = v.val[1], vn[1] = v.val[2], vn[2] = v.val[3];
        vn[3] = vextq_u8(v.val[0], vld1q_dup_u8(q + 64), 1);
        {
            /*
			 * The table registers are loaded per block (5 loads)
			 * instead of being live across the loop: that spilled
			 * and rematerialized ~60 instructions per block.
			 */
            const uint8_t *tp = lex_structure_table, *gp = lex_group_table,
                          *cp = lex::class_table.data();
            std::array<uint8x16_t, 4> hv;

            __asm__("" : "+r"(tp), "+r"(gp), "+r"(cp));
            for (size_t k = 0; k < 4; k++)
                hv[k] = vsubq_u8(v.val[k], k64); /* 64..127 -> 0..63 */
            const uint8x16x4_t t0 = vld1q_u8_x4(tp), t1 = vld1q_u8_x4(tp + 64);

            for (size_t k = 0; k < 4; k++)
                t[k] = vqtbx4q_u8(vqtbl4q_u8(t0, v.val[k]), t1, hv[k]);
            const uint8x16x4_t c0 = vld1q_u8_x4(cp), c1 = vld1q_u8_x4(cp + 64);

            for (size_t k = 0; k < 4; k++)
                c[k] = vqtbx4q_u8(vqtbl4q_u8(c0, v.val[k]), c1, hv[k]);
            const uint8x16x4_t g = vld1q_u8_x4(gp);

            for (size_t k = 0; k < 4; k++)
                gn[k] = vqtbl4q_u8(g, vn[k]), tg[k] = vandq_u8(t[k], gn[k]);
        }
#define MASK(j, expr)                                                          \
    do {                                                                       \
        for (size_t k = 0; k < 4; k++)                                         \
            r[k] = (expr);                                                     \
        m[j][b] = lex_mask_pack(r[0], r[1], r[2], r[3]);                       \
    } while (0)
        MASK(LEX_MASK_PREFIX, vtstq_u8(t[k], b16));
        /* bit 7: a pair by the tables, or a doubling character doubled (ttab bit 0 shifted up) */
        MASK(
            LEX_MASK_PAIR,
            vorrq_u8(vtstq_u8(tg[k], pairb),
                     vshlq_n_u8(vandq_u8(t[k], vceqq_u8(v.val[k], vn[k])), 7)));
        /* bit 7: handler, non-ASCII, comment or digraph */
        MASK(LEX_MASK_HANDLER,
             vorrq_u8(vorrq_u8(t[k], v.val[k]), vshlq_n_u8(tg[k], 1)));
        MASK(LEX_MASK_IDENTIFIER, vtstq_u8(c[k], mid));
        MASK(LEX_MASK_WHITESPACE, vtstq_u8(c[k], mws));
        MASK(LEX_MASK_NEWLINE, c[k]);
        MASK(LEX_MASK_DIGIT, vtstq_u8(c[k], mdg));
        MASK(LEX_MASK_SIGN_NEXT, gn[k]);
#undef MASK
    }
}

/* ---- NEON searches -------------------------------------------------- */

/* 4 bits per byte -> 64-bit mask; returns the byte index of the first hit */
static inline uint64_t lex_nibbles_first_index(uint8x16_t eq)
{
    return vget_lane_u64(
        vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(eq), 4)), 0);
}

/* first position >= p holding '*' before '/', a backslash or NUL */
static inline size_t lex_comment_end_find(const char *s, size_t p)
{
    const uint8x16_t star = vdupq_n_u8('*'), sl = vdupq_n_u8('/'),
                     bs = vdupq_n_u8('\\');

    for (;; p += 16) {
        uint8x16_t v = vld1q_u8(common::object_at<const uint8_t>(s) + p),
                   w = vld1q_u8(common::object_at<const uint8_t>(s) + p + 1);
        uint64_t m = lex_nibbles_first_index(
            vorrq_u8(vandq_u8(vceqq_u8(v, star), vceqq_u8(w, sl)),
                     vorrq_u8(vceqq_u8(v, bs), vceqzq_u8(v))));

        if (m)
            return p + static_cast<size_t>(std::countr_zero(m) >> 2);
    }
}

/* first position >= p holding '\n', '\r' or NUL */
static inline size_t lex_line_end_find(const char *s, size_t p)
{
    const uint8x16_t nl = vdupq_n_u8('\n'), cr = vdupq_n_u8('\r');

    for (;; p += 16) {
        uint8x16_t v = vld1q_u8(common::object_at<const uint8_t>(s) + p);
        uint64_t m = lex_nibbles_first_index(
            vorrq_u8(vorrq_u8(vceqq_u8(v, nl), vceqq_u8(v, cr)), vceqzq_u8(v)));

        if (m)
            return p + static_cast<size_t>(std::countr_zero(m) >> 2);
    }
}

/* first position >= p holding q, a backslash or a byte <= '\r' */
static inline size_t lex_quote_find(const char *s, size_t p, uint8_t q)
{
    const uint8x16_t vq = vdupq_n_u8(q), bs = vdupq_n_u8('\\'),
                     cr = vdupq_n_u8('\r');

    for (;; p += 16) {
        uint8x16_t v = vld1q_u8(common::object_at<const uint8_t>(s) + p);
        uint8x16_t hit = vorrq_u8(vorrq_u8(vceqq_u8(v, vq), vceqq_u8(v, bs)),
                                  vcleq_u8(v, cr));
        uint64_t m = lex_nibbles_first_index(hit);

        if (m)
            return p + static_cast<size_t>(std::countr_zero(m) >> 2);
    }
}

#else /* !__ARM_NEON */

#ifdef LEX_X86_SIMD
#define lex_bytes_classify classify_scalar
#define lex_comment_end_find find_cend_scalar
#define lex_line_end_find find_nl_scalar
#define lex_quote_find find_quote_scalar
#endif

/* Portable fallback; also independent searches for the scalar oracle. */

static void lex_bytes_classify(const uint8_t *s, size_t from, size_t to,
                               uint64_t **m)
{
    for (size_t b = from; b < to; b++) {
        const uint8_t *q = s + 64 * b;
        uint64_t mp = 0, mpair = 0, mx = 0, mid = 0, mws = 0, mnl = 0, mdg = 0,
                 mns = 0;

        for (int i = 0; i < 64; i++) {
            unsigned x = q[i], y = q[i + 1];
            unsigned t = x < 128 ? lex_structure_table[x] : 0,
                     c = x < 128 ? lex::class_table[x] : 0;
            unsigned gn = y < 64 ? lex_group_table[y] : 0, tg = t & gn;
            uint64_t bit = static_cast<uint64_t>(1) << i;

            if (t & 16)
                mp |= bit;
            if ((tg & 0x0e) || ((t & 1) && x == y))
                mpair |= bit;
            if ((t | x) & 128 || (tg & 64))
                mx |= bit;
            if (c & 0x1f)
                mid |= bit;
            if (c & 0xe0)
                mws |= bit;
            if (c & 0x80)
                mnl |= bit;
            if (c & 0x04)
                mdg |= bit;
            if (gn & 128)
                mns |= bit;
        }
        m[LEX_MASK_PREFIX][b] = mp, m[LEX_MASK_PAIR][b] = mpair,
        m[LEX_MASK_HANDLER][b] = mx, m[LEX_MASK_IDENTIFIER][b] = mid;
        m[LEX_MASK_WHITESPACE][b] = mws, m[LEX_MASK_NEWLINE][b] = mnl,
        m[LEX_MASK_DIGIT][b] = mdg, m[LEX_MASK_SIGN_NEXT][b] = mns;
    }
}

/* first position >= p holding '*' before '/', a backslash or NUL */
static inline size_t lex_comment_end_find(const char *s, size_t p)
{
    for (;; p++)
        if ((s[p] == '*' && s[p + 1] == '/') || s[p] == '\\' || !s[p])
            return p;
}

/* first position >= p holding '\n', '\r' or NUL */
static inline size_t lex_line_end_find(const char *s, size_t p)
{
    for (;; p++)
        if (s[p] == '\n' || s[p] == '\r' || !s[p])
            return p;
}

/* first position >= p holding q, a backslash or a byte <= '\r' */
static inline size_t lex_quote_find(const char *s, size_t p, uint8_t q)
{
    for (;; p++) {
        auto ch = static_cast<uint8_t>(s[p]);

        if (ch == q || ch == '\\' || ch <= '\r')
            return p;
    }
}
#ifdef LEX_X86_SIMD
#undef lex_bytes_classify
#undef lex_comment_end_find
#undef lex_line_end_find
#undef lex_quote_find
static void (*lex_bytes_classify)(const uint8_t *, size_t, size_t,
                                  uint64_t **) = classify_scalar;
static size_t (*lex_comment_end_find)(const char *, size_t) = find_cend_scalar;
static size_t (*lex_line_end_find)(const char *, size_t) = find_nl_scalar;
static size_t (*lex_quote_find)(const char *, size_t,
                                uint8_t) = find_quote_scalar;

#ifdef __cplusplus
extern "C" {
#endif
void lex_bytes_classify_avx512(const uint8_t *, size_t, size_t, uint64_t **);
void lex_bytes_classify_avx2(const uint8_t *, size_t, size_t, uint64_t **);
size_t lex_comment_end_find_avx2(const char *, size_t);
size_t lex_line_end_find_avx2(const char *, size_t);
size_t lex_quote_find_avx2(const char *, size_t, uint8_t);
#ifdef __cplusplus
}
#endif

/* Called under lex_tables_once, before the lexer publishes its dispatch table.
 * The compiler's CPU detector checks OSXSAVE/XCR0 as well as CPUID, so a
 * CPU feature is usable only when the OS preserves the required registers.
 * VCC_LEX_SIMD caps the choice for testing; it cannot enable unsupported ISA. */
static void simd_init_x86()
{
    const char *cap = getenv("VCC_LEX_SIMD");
    X86Features features, disabled;
    const char *cpu = nullptr;
    if (cap && !strcmp(cap, "scalar"))
        return;
    if (!port::x86_native_features(&features, &disabled, &cpu) ||
        !x64::x86_feature_has(features, X86_FEATURE_AVX2))
        return;
    lex::lex_bytes_classify = lex_bytes_classify_avx2;
    lex::lex_comment_end_find = lex_comment_end_find_avx2;
    lex::lex_line_end_find = lex_line_end_find_avx2;
    lex::lex_quote_find = lex_quote_find_avx2;
    if (cap && !strcmp(cap, "avx2"))
        return;
    if (x64::x86_feature_has(features, X86_FEATURE_AVX512F) &&
        x64::x86_feature_has(features, X86_FEATURE_AVX512BW) &&
        x64::x86_feature_has(features, X86_FEATURE_AVX512VBMI))
        lex::lex_bytes_classify = lex_bytes_classify_avx512;
}
#endif
#endif /* host SIMD */

/* ---- pass 2: tokens ------------------------------------------------- */

static constexpr int LexClassOther = 0, LexClassWhitespace = 1,
                     LexClassNewline = 2, LexClassCarriageReturn = 3,
                     LexClassNul = 4, LexClassIdentifier = 5,
                     LexClassLiteralPrefix = 6, LexClassDigit = 7,
                     LexClassPunctuator = 8, LexClassSingleQuote = 9,
                     LexClassDoubleQuote = 10, LexClassBackslash = 11,
                     LexClassHighBit = 12;

static std::array<uint8_t, 256> byte_class_table;
static std::array<uint8_t, 256> identifier_byte_table;

/* fast path classes and punctuator table */
static constexpr int LexFastIdentifier = 0, LexFastNumber = 1,
                     LexFastPunctuator = 2, LexFastSlow = 3;
static constexpr int LexPunctuatorAlternative = 1 << 11,
                     LexPunctuatorSlow = 1 << 12;
static std::array<uint8_t, 256> fast_class_table;
static std::array<uint8_t, 256>
    punctuator_row_table; /* row in ptab, 0 = not a punctuator */
static std::array<std::array<uint16_t, 256>, 27>
    punctuator_table; /* kind | len << 8 | PT_* */
struct PunctuatorAlternativeTableRow {
    uint8_t c, kind, len;
};
static std::array<PunctuatorAlternativeTableRow, lex::LexTokenKindCount>
    punctuator_alternative_table;
static std::array<uint8_t, 1 << 16>
    punctuator_kind_table; /* punctuator kind by its first two bytes (LE) */

static void tables_init()
{
#ifdef LEX_X86_SIMD
    lex::simd_init_x86();
#endif
    for (int c = 0; c < 256; c++) {
        uint8_t k = lex::LexClassOther;

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
            c == '$')
            k = lex::LexClassIdentifier;
        if (c == 'L' || c == 'u' || c == 'U' || c == 'R')
            k = lex::LexClassLiteralPrefix;
        if (c >= '0' && c <= '9')
            k = lex::LexClassDigit;
        if (c >= 0x80)
            k = lex::LexClassHighBit;
        if (c && strchr("[](){}.&*+-~!/%<>^|?:;=,#", c))
            k = lex::LexClassPunctuator;
        lex::identifier_byte_table[static_cast<size_t>(c)] =
            k == lex::LexClassIdentifier || k == lex::LexClassLiteralPrefix ||
            k == lex::LexClassDigit;
        lex::byte_class_table[static_cast<size_t>(c)] = k;
    }
    lex::byte_class_table[' '] = lex::byte_class_table['\t'] =
        lex::byte_class_table['\v'] = lex::byte_class_table['\f'] =
            lex::LexClassWhitespace;
    lex::byte_class_table['\n'] = lex::LexClassNewline;
    lex::byte_class_table['\r'] = lex::LexClassCarriageReturn;
    lex::byte_class_table[0] = lex::LexClassNul;
    lex::byte_class_table['\''] = lex::LexClassSingleQuote;
    lex::byte_class_table['"'] = lex::LexClassDoubleQuote;
    lex::byte_class_table['\\'] = lex::LexClassBackslash;

    static constexpr std::string_view pch = "[](){}~?;,.&|+-*^=!#:<>%/";
    struct Row {
        char a, b;
        uint8_t kind;
    };
    static const auto two = std::to_array<Row>({
        {.a = '&', .b = '&', .kind = lex::LexTokenAmpersandAmpersand},
        {.a = '&', .b = '=', .kind = lex::LexTokenAmpersandEqual},
        {.a = '|', .b = '|', .kind = lex::LexTokenPipePipe},
        {.a = '|', .b = '=', .kind = lex::LexTokenPipeEqual},
        {.a = '+', .b = '+', .kind = lex::LexTokenPlusPlus},
        {.a = '+', .b = '=', .kind = lex::LexTokenPlusEqual},
        {.a = '-', .b = '>', .kind = lex::LexTokenArrow},
        {.a = '-', .b = '-', .kind = lex::LexTokenMinusMinus},
        {.a = '-', .b = '=', .kind = lex::LexTokenMinusEqual},
        {.a = '*', .b = '=', .kind = lex::LexTokenStarEqual},
        {.a = '^', .b = '=', .kind = lex::LexTokenCaretEqual},
        {.a = '=', .b = '=', .kind = lex::LexTokenEqualEqual},
        {.a = '!', .b = '=', .kind = lex::LexTokenExclamationEqual},
        {.a = '#', .b = '#', .kind = lex::LexTokenHashHash},
        {.a = ':', .b = ':', .kind = lex::LexTokenColonColon},
        {.a = ':', .b = '>', .kind = lex::LexTokenRightSquare},
        {.a = '<', .b = '<', .kind = lex::LexTokenLessLess},
        {.a = '<', .b = '=', .kind = lex::LexTokenLessEqual},
        {.a = '<', .b = ':', .kind = lex::LexTokenLeftSquare},
        {.a = '<', .b = '%', .kind = lex::LexTokenLeftBrace},
        {.a = '>', .b = '>', .kind = lex::LexTokenGreaterGreater},
        {.a = '>', .b = '=', .kind = lex::LexTokenGreaterEqual},
        {.a = '%', .b = '=', .kind = lex::LexTokenPercentEqual},
        {.a = '%', .b = '>', .kind = lex::LexTokenRightBrace},
        {.a = '/', .b = '=', .kind = lex::LexTokenSlashEqual},
    });
    static constexpr auto one = std::to_array<uint8_t>({
        lex::LexTokenLeftSquare,  lex::LexTokenRightSquare,
        lex::LexTokenLeftParen,   lex::LexTokenRightParen,
        lex::LexTokenLeftBrace,   lex::LexTokenRightBrace,
        lex::LexTokenTilde,       lex::LexTokenQuestion,
        lex::LexTokenSemicolon,   lex::LexTokenComma,
        lex::LexTokenPeriod,      lex::LexTokenAmpersand,
        lex::LexTokenPipe,        lex::LexTokenPlus,
        lex::LexTokenMinus,       lex::LexTokenStar,
        lex::LexTokenCaret,       lex::LexTokenEqual,
        lex::LexTokenExclamation, lex::LexTokenHash,
        lex::LexTokenColon,       lex::LexTokenLess,
        lex::LexTokenGreater,     lex::LexTokenPercent,
        lex::LexTokenSlash,
    });

    for (unsigned char &c : lex::fast_class_table)
        c = lex::LexFastSlow;
    for (int c = 0; c < 256; c++)
        if (lex::identifier_byte_table[static_cast<size_t>(c)]) {
            if (c >= '0' && c <= '9') {
                lex::fast_class_table[static_cast<size_t>(c)] =
                    lex::LexFastNumber;
            } else {
                lex::fast_class_table[static_cast<size_t>(c)] =
                    lex::LexFastIdentifier;
            }
        }
    for (size_t i = 0; i < pch.size(); i++) {
        auto c = static_cast<uint8_t>(pch[i]);

        lex::fast_class_table[c] = lex::LexFastPunctuator;
        lex::punctuator_row_table[c] = static_cast<uint8_t>(i + 1);
        for (int d = 0; d < 256; d++)
            lex::punctuator_table[i + 1][static_cast<size_t>(d)] =
                static_cast<uint16_t>(one[i] | 1 << 8);
        lex::punctuator_table[i + 1]['\\'] |=
            lex::LexPunctuatorSlow; /* maybe a splice */
    }
    for (auto i : two)
        lex::punctuator_table[lex::punctuator_row_table[static_cast<uint8_t>(
            i.a)]][static_cast<uint8_t>(i.b)] =
            static_cast<uint16_t>(i.kind | 2 << 8);
    /* three-character forms: decided by the third character */
    lex::punctuator_table[lex::punctuator_row_table['<']]['<'] |=
        lex::LexPunctuatorAlternative;
    lex::punctuator_alternative_table[lex::LexTokenLessLess].c = '=',
    lex::punctuator_alternative_table[lex::LexTokenLessLess].kind =
        lex::LexTokenLessLessEqual,
    lex::punctuator_alternative_table[lex::LexTokenLessLess].len = 3;
    lex::punctuator_table[lex::punctuator_row_table['>']]['>'] |=
        lex::LexPunctuatorAlternative;
    lex::punctuator_alternative_table[lex::LexTokenGreaterGreater].c = '=',
    lex::punctuator_alternative_table[lex::LexTokenGreaterGreater].kind =
        lex::LexTokenGreaterGreaterEqual,
    lex::punctuator_alternative_table[lex::LexTokenGreaterGreater].len = 3;
    lex::punctuator_table[lex::punctuator_row_table['.']]['.'] |=
        lex::LexPunctuatorAlternative; /* ".." is '.' unless "..." */
    lex::punctuator_alternative_table[lex::LexTokenPeriod].c = '.',
    lex::punctuator_alternative_table[lex::LexTokenPeriod].kind =
        lex::LexTokenEllipsis,
    lex::punctuator_alternative_table[lex::LexTokenPeriod].len = 3;
    /* to the handlers: comments, ".5", "%:" (maybe "%:%:") */
    lex::punctuator_table[lex::punctuator_row_table['/']]['*'] |=
        lex::LexPunctuatorSlow;
    lex::punctuator_table[lex::punctuator_row_table['/']]['/'] |=
        lex::LexPunctuatorSlow;
    lex::punctuator_table[lex::punctuator_row_table['%']][':'] |=
        lex::LexPunctuatorSlow;
    for (int d = '0'; d <= '9'; d++)
        lex::punctuator_table[lex::punctuator_row_table['.']]
                             [static_cast<size_t>(d)] |= lex::LexPunctuatorSlow;
    for (int c = 0; c < 256; c++)
        for (int d = 0; d < 256; d++)
            lex::punctuator_kind_table[static_cast<size_t>(c | d << 8)] =
                static_cast<uint8_t>(
                    lex::punctuator_table
                        [lex::punctuator_row_table[static_cast<size_t>(c)]]
                        [static_cast<size_t>(d)] &
                    0xff);
    /*
	 * The structural loop takes every token's kind from ktab: a token
	 * starting with an identifier character is an identifier or (digit) a
	 * number, and ".5" a number (".." always goes to the handlers).
	 */
    for (int c = 0; c < 256; c++)
        for (int d = 0; d < 256; d++) {
            if (lex::identifier_byte_table[static_cast<size_t>(c)]) {
                if (c >= '0' && c <= '9') {
                    lex::punctuator_kind_table[static_cast<size_t>(
                        c | d << 8)] = lex::LexTokenNumber;
                } else {
                    lex::punctuator_kind_table[static_cast<size_t>(
                        c | d << 8)] = lex::LexTokenIdentifier;
                }
            }
            if (c == '.' && d >= '0' && d <= '9')
                lex::punctuator_kind_table[static_cast<size_t>(c | d << 8)] =
                    lex::LexTokenNumber;
        }
}

/* length of the line splice ("\\", horizontal space, newline) at p, or 0 */
static inline size_t splice_length(const char *s, size_t p)
{
    size_t q = p + 1;

    if (s[p] != '\\')
        return 0;
    while (s[q] == ' ' || s[q] == '\t' || s[q] == '\v' || s[q] == '\f')
        q++;
    if (s[q] != '\n' && s[q] != '\r')
        return 0;
    /* \r\n and \n\r are one newline */
    return q + 1 +
           ((s[q + 1] == '\n' || s[q + 1] == '\r') && s[q + 1] != s[q]) - p;
}

static inline size_t splices_skip(const char *s, size_t p)
{
    size_t n = 0;

    while ((n = lex::splice_length(s, p)))
        p += n;
    return p;
}

/* position of the logical character after the one at p */
static inline size_t character_next(const char *s, size_t p)
{
    p++;
    if (s[p] == '\\') [[unlikely]]
        p = lex::splices_skip(s, p);
    return p;
}

static size_t utf8_length(const uint8_t *s);

/* what this thread's tokenize() takes into identifiers */
/* the usual dialect's: C before C23 */
static constexpr IdentifierCharacters usual_characters = {
    .mathematical = false, .universal_names = true};
static thread_local IdentifierCharacters identifier_characters =
    usual_characters;
thread_local IdentifierCharacters dialect_characters;

/* C11 annex D: characters allowed in identifiers */
static bool character_is_c11_identifier(uint32_t c, bool first)
{
    static constexpr std::array<std::array<uint32_t, 2>, 31> r = {
        {{0xa8, 0xa8},     {0xaa, 0xaa},     {0xad, 0xad},     {0xaf, 0xaf},
         {0xb2, 0xb5},     {0xb7, 0xba},     {0xbc, 0xbe},     {0xc0, 0xd6},
         {0xd8, 0xf6},     {0xf8, 0xff},     {0x100, 0x167f},  {0x1681, 0x180d},
         {0x180f, 0x1fff}, {0x200b, 0x200d}, {0x202a, 0x202e}, {0x203f, 0x2040},
         {0x2054, 0x2054}, {0x2060, 0x206f}, {0x2070, 0x218f}, {0x2460, 0x24ff},
         {0x2776, 0x2793}, {0x2c00, 0x2dff}, {0x2e80, 0x2fff}, {0x3004, 0x3007},
         {0x3021, 0x302f}, {0x3031, 0x303f}, {0x3040, 0xd7ff}, {0xf900, 0xfd3d},
         {0xfd40, 0xfdcf}, {0xfdf0, 0xfe44}, {0xfe47, 0xfffd}}};

    if (first && ((c >= 0x300 && c <= 0x36f) || (c >= 0x1dc0 && c <= 0x1dff) ||
                  (c >= 0x20d0 && c <= 0x20ff) || (c >= 0xfe20 && c <= 0xfe2f)))
        return false;
    if (c >= 0x10000)
        return c <= 0xeffff && (c & 0xffff) <= 0xfffd;
    for (const auto &i : r)
        if (c >= i[0] && c <= i[1])
            return true;
    return false;
}

/* clang's mathematical notation, in identifiers of C++ and C23
   ([ext:clang_mathematical_notation]) beyond annex D's */
static bool character_is_mathematical(uint32_t c)
{
    return c == 0x2202 || c == 0x2207 || c == 0x221e;
}

static bool character_is_identifier(uint32_t c, bool first,
                                    IdentifierCharacters allowed)
{
    if (lex::character_is_mathematical(c))
        return allowed.mathematical;
    return lex::character_is_c11_identifier(c, first);
}

UniversalCharacterName universal_character_name(const char *s, size_t n)
{
    constexpr UniversalCharacterName none{};
    if (n < 3 || s[0] != '\\' || (s[1] != 'u' && s[1] != 'U' && s[1] != 'N'))
        return none;
    size_t p = 2, digits = 4;
    bool braced = s[1] != 'U' && s[2] == '{';
    if (s[1] == 'U')
        digits = 8;
    if (braced)
        p++;
    const size_t start = p;
    UniversalCharacterName found{.length = 0, .code_point = 0};
    if (s[1] == 'N') {
        if (!braced)
            return none;
        while (p < n && s[p] && s[p] != '}' && s[p] != '\n' && s[p] != '\r')
            p++;
        if (p > start)
            found.code_point =
                lex::code_point_of_unicode_name(s + start, p - start);
    } else {
        while (p < n && (braced || p - start < digits)) {
            const int h = common::hex_digit_value(static_cast<uint8_t>(s[p]));
            if (h < 0)
                break;
            if (found.code_point > 0x10ffff)
                found.code_point = UINT32_MAX;
            else
                found.code_point =
                    found.code_point << 4 | static_cast<uint32_t>(h);
            p++;
        }
        if (!braced && p - start != digits)
            return none;
    }
    if (braced) {
        if (p == start || p >= n || s[p] != '}')
            return none;
        p++;
    }
    found.length = p;
    return found;
}

/*
 * Length of an identifier character outside ASCII at p: a
 * universal-character-name or a UTF-8 sequence for an allowed code point;
 * else 0.  dialect_characters gets what another dialect would say otherwise.
 */
static size_t identifier_extended_length(const char *s, size_t p, bool first)
{
    const uint8_t *u = common::object_at<const uint8_t>(s) + p;
    const IdentifierCharacters allowed = lex::identifier_characters;
    uint32_t c = 0;
    size_t n = 0;

    if (u[0] == '\\') {
        UniversalCharacterName name =
            lex::universal_character_name(s + p, SIZE_MAX);
        if (!name.length)
            return 0;
        c = name.code_point;
        n = name.length;
        if (u[1] != 'N') {
            lex::dialect_characters.universal_names = true;
            if (!allowed.universal_names)
                return 0;
        }
    } else if (u[0] >= 0x80) {
        n = lex::utf8_length(u);
        if (n == 1)
            return 0;
        if (n == 2) {
            c = static_cast<uint32_t>(u[0] & 0x1f);
        } else if (n == 3) {
            c = static_cast<uint32_t>(u[0] & 0x0f);
        } else {
            c = static_cast<uint32_t>(u[0] & 0x07);
        }
        for (size_t i = 1; i < n; i++)
            c = c << 6 | (u[i] & 0x3f);
    } else {
        return 0;
    }
    if (lex::character_is_mathematical(c))
        lex::dialect_characters.mathematical = true;
    if (lex::character_is_identifier(c, first, allowed))
        return n;
    return 0;
}

size_t identifier_escape_length(const char *s, size_t n, bool first,
                                IdentifierCharacters allowed)
{
    UniversalCharacterName name = lex::universal_character_name(s, n);
    if (!name.length || (s[1] != 'N' && !allowed.universal_names) ||
        !lex::character_is_identifier(name.code_point, first, allowed))
        return 0;
    return name.length;
}

static inline bool character_is_exponent(char c)
{
    return c == 'e' || c == 'E' || c == 'p' || c == 'P';
}

/* end of a pp-number whose first character ends before p */
static inline size_t number_run_end(const char *s, size_t p)
{
    while (lex::identifier_byte_table[static_cast<uint8_t>(s[p])])
        p++;
    return p;
}

static size_t number_end(const char *s, size_t p, unsigned *fl)
{
    for (;;) {
        char c = 0;

        p = lex::number_run_end(s, p);
        c = s[p];
        if (c == '.' ||
            ((c == '+' || c == '-') && lex::character_is_exponent(s[p - 1]))) {
            p++;
            continue;
        }
        if (static_cast<uint8_t>(c) >= 0x80 ||
            (c == '\\' && lex::identifier_extended_length(s, p, false)))
            [[unlikely]] {
            size_t l = lex::identifier_extended_length(s, p, false);

            if (l) {
                p += l;
                continue;
            }
        }
        if (c == '\\') [[unlikely]] {
            size_t q = lex::splices_skip(s, p);
            char d = s[q];

            size_t l = 0;

            if (q != p &&
                (lex::identifier_byte_table[static_cast<uint8_t>(d)] ||
                 d == '.' ||
                 ((d == '+' || d == '-') &&
                  lex::character_is_exponent(s[p - 1])))) {
                *fl |= lex::LexTokenFlagSpliced;
                p = q + 1;
                continue;
            }
            if (q != p && (l = lex::identifier_extended_length(s, q, false))) {
                *fl |= lex::LexTokenFlagSpliced;
                p = q + l;
                continue;
            }
        }
        return p;
    }
}

static inline size_t identifier_end(const char *s, size_t p, unsigned *fl)
{
    p = lex::number_run_end(s, p);
    while (s[p] == '\\' || static_cast<uint8_t>(s[p]) >= 0x80) [[unlikely]] {
        size_t q = lex::splices_skip(s, p), l = 0;

        if (q != p && lex::identifier_byte_table[static_cast<uint8_t>(s[q])]) {
            *fl |= lex::LexTokenFlagSpliced;
            p = lex::number_run_end(s, q);
        } else if ((l = lex::identifier_extended_length(s, q, false))) {
            if (q != p)
                *fl |= lex::LexTokenFlagSpliced;
            p = lex::number_run_end(s, q + l);
        } else {
            break;
        }
    }
    return p;
}

/*
 * Character or string literal; p is at the opening quote.  Returns the end,
 * or 0 if it is unterminated (the caller makes an unknown token up to *end).
 */
static size_t quoted_end(const char *s, size_t n, size_t p, uint8_t q,
                         unsigned *fl, size_t *bad)
{
    for (p++;;) {
        uint8_t c = 0;

        p = lex::lex_quote_find(s, p, q);
        c = static_cast<uint8_t>(s[p]);
        if (c == q)
            return p + 1;
        if (c == '\\') {
            size_t l = lex::splice_length(s, p);

            if (l) {
                *fl |= lex::LexTokenFlagSpliced;
                p += l;
                continue;
            }
            /* escape: skip the next logical character */
            l = lex::splices_skip(s, p + 1);
            if (l != p + 1)
                *fl |= lex::LexTokenFlagSpliced;
            if (s[l] == '\n' || s[l] == '\r' || l >= n) {
                *bad = l;
                return 0;
            }
            p = l + 1;
            continue;
        }
        if (c == '\n' || c == '\r' || p >= n) {
            *bad = p;
            return 0;
        }
        p++; /* other control character */
    }
}

static inline bool character_is_raw_delimiter(uint8_t c)
{
    return c > ' ' && c < 0x7f && c != '(' && c != ')' && c != '\\';
}

/* raw string literal; p is at the '"'.  0 if invalid (*bad = end) */
static size_t raw_string_end(const char *s, size_t n, size_t p, size_t *bad)
{
    size_t d = p + 1, dl = 0, i = 0;

    while (dl < 16 &&
           lex::character_is_raw_delimiter(static_cast<uint8_t>(s[d + dl])))
        dl++;
    if (s[d + dl] != '(') {
        for (i = d; i < n && s[i] != '"'; i++)
            ;
        if (i < n) {
            *bad = i + 1;
        } else {
            *bad = n;
        }
        return 0;
    }
    for (i = d + dl + 1; i < n; i++)
        if (s[i] == ')' && i + 1 + dl < n + 1 &&
            !memcmp(s + i + 1, s + d, dl) && s[i + 1 + dl] == '"')
            return i + 2 + dl;
    *bad = n;
    return 0;
}

/* length of the UTF-8 sequence at p (1 if invalid) */
static size_t utf8_length(const uint8_t *s)
{
    if (s[0] >= 0xc2 && s[0] <= 0xdf && (s[1] & 0xc0) == 0x80)
        return 2;
    if (s[0] >= 0xe0 && s[0] <= 0xef && (s[1] & 0xc0) == 0x80 &&
        (s[2] & 0xc0) == 0x80)
        return 3;
    if (s[0] >= 0xf0 && s[0] <= 0xf4 && (s[1] & 0xc0) == 0x80 &&
        (s[2] & 0xc0) == 0x80 && (s[3] & 0xc0) == 0x80)
        return 4;
    return 1;
}

size_t scratch_size(size_t size)
{
    /* four masks (with two spare words) and the identifier list */
    return LEX_MASK_COUNT * (size / 64 + 3) * sizeof(uint64_t) +
           (size + 2) * sizeof(uint32_t);
}

thread_local int identifiers_not_interned;
static port::Once tables_once = PORT_ONCE_INIT;

/*
 * Mask bits from position p: one unaligned load at byte p / 8, so only the
 * low 64 - p % 8 bits are valid, the rest are zero (m[(p >> 6) + 1] must
 * exist).
 */
static inline uint64_t mask_window(const uint64_t *m, size_t p)
{
    uint64_t x = 0;

    memcpy(&x, common::object_at<const char>(m) + (p >> 3), 8);
    return x >> (p & 7);
}

/*
 * Literal with an encoding prefix: the identifier-like prefix is st..p and
 * a quote (perhaps after splices) follows.  Returns the end of the literal
 * and sets *kind, or 0 if st..p is not a prefix (it is an identifier).
 */
static VNOINLINE size_t literal_prefixed_end(const char *s, size_t n, size_t st,
                                             size_t p, unsigned *fl,
                                             unsigned *kind)
{
    struct Row {
        std::array<char, 4> s;
        uint8_t sq, dq;
    };
    static const auto pf = std::to_array<Row>({
        {.s = {"L"},
         .sq = lex::LexTokenWideCharacter,
         .dq = lex::LexTokenWideString},
        {.s = {"u"},
         .sq = lex::LexTokenUtf16Character,
         .dq = lex::LexTokenUtf16String},
        {.s = {"U"},
         .sq = lex::LexTokenUtf32Character,
         .dq = lex::LexTokenUtf32String},
        {.s = {"u8"}, .sq = 0, .dq = lex::LexTokenUtf8String},
        {.s = {"R"}, .sq = 0, .dq = lex::LexTokenString},
        {.s = {"LR"}, .sq = 0, .dq = lex::LexTokenWideString},
        {.s = {"uR"}, .sq = 0, .dq = lex::LexTokenUtf16String},
        {.s = {"UR"}, .sq = 0, .dq = lex::LexTokenUtf32String},
        {.s = {"u8R"}, .sq = 0, .dq = lex::LexTokenUtf8String},
    });
    size_t q = s[p] == '\\' ? lex::splices_skip(s, p) : p, l = 0, a = 0, b = 0,
           bad = 0;
    auto qc = static_cast<uint8_t>(s[q]);
    std::array<char, 8> pre;

    if (qc != '"' && qc != '\'')
        return 0;
    if (p - st <= 3 && !(*fl & lex::LexTokenFlagSpliced)) {
        memcpy(pre.data(), s + st, p - st);
        l = p - st;
    } else if (p - st < 64) {
        std::array<char, 64> tmp;
        lex::Token tt = {.off = static_cast<uint32_t>(st),
                         .len = static_cast<uint32_t>(p - st),
                         .flags = lex::LexTokenFlagSpliced};

        l = lex::token_spell(s, &tt, tmp.data());
        if (l <= 3)
            memcpy(pre.data(), tmp.data(), l);
        else
            l = 0;
    }
    for (unsigned i = 0; l && i < pf.size(); i++) {
        if (strlen(pf[i].s.data()) != l ||
            memcmp(pf[i].s.data(), pre.data(), l))
            continue;
        if (qc == '"' && pre[l - 1] == 'R') {
            a = lex::raw_string_end(s, n, q, &bad);
            *kind = pf[i].dq;
            if (a)
                *fl |= lex::LexTokenFlagRawString;
        } else if (qc == '"') {
            a = lex::quoted_end(s, n, q, '"', fl, &bad);
            *kind = pf[i].dq;
        } else if (pf[i].sq) {
            b = lex::character_next(s, q);
            if (s[b] == '\'') {
                a = 0;
                bad = b + 1;
            } else {
                a = lex::quoted_end(s, n, q, '\'', fl, &bad);
            }
            *kind = pf[i].sq;
        } else {
            return 0;
        }
        if (q != p)
            *fl |= lex::LexTokenFlagSpliced;
        if (!a) {
            *kind = lex::LexTokenUnknown;
            a = bad;
        }
        return a;
    }
    return 0;
}

/* an identifier with a splice in it: intern its cleaned spelling */
static VNOINLINE uint32_t identifier_dirty_intern(const char *s, size_t st,
                                                  size_t p)
{
    std::array<char, 4096> tmp;
    lex::Token tt = {.off = static_cast<uint32_t>(st),
                     .len = static_cast<uint32_t>(p - st),
                     .flags = lex::LexTokenFlagSpliced};
    size_t l = 0;
    if (p - st < sizeof(tmp)) {
        l = lex::token_spell(s, &tt, tmp.data());
    } else {
        l = 0;
    }

    return port::intern_copy(tmp.data(), l);
}

/*
 * intern the identifiers il[0..ni): their token addresses truncated to 32
 * bits, taken relative to out (a loop of its own: registers)
 */
static VNOINLINE void identifiers_intern(port::InternCache *ic, const char *s,
                                         lex::Token *out, const uint32_t *il,
                                         uint32_t ni)
{
    for (uint32_t i = 0; i < ni; i++) {
        auto *k = common::object_at<lex::Token>(
            common::object_at<char>(out) +
            (il[i] - static_cast<uint32_t>(std::bit_cast<uintptr_t>(out))));

        k->id = port::intern_fast(ic, s + k->off, k->len);
    }
}

/*
 * Classify blocks [from, to) clamped to the file's nblk blocks; the block
 * holding the end gets nothing but X past it.  Returns the new end.
 */
static size_t blocks_classify(const char *s, size_t n, size_t nblk, size_t from,
                              size_t to, uint64_t **m)
{
    common::keep_min(to, nblk);
    lex::lex_bytes_classify(common::object_at<const uint8_t>(s), from, to, m);
    if (from <= (n >> 6) && (n >> 6) < to) {
        for (int j = 0; j < LEX_MASK_COUNT; j++)
            if (j != LEX_MASK_HANDLER)
                m[j][n >> 6] &= ~(~0ull << (n & 63));
        m[LEX_MASK_HANDLER][n >> 6] |= ~0ull << (n & 63);
    }
    if (to == nblk) {
        return static_cast<size_t>(-1) >> 1;
    }
    return to;
}

// NOLINTBEGIN(cppcoreguidelines-macro-usage): parts of lex(), which jump to its labels and change its variables
/* a token with a splice before its first character starts at the splice */
#define FLAGS() ((uint8_t)(fl | (gap != st ? lex::LexTokenFlagSpliced : 0)))

/* the byte handlers: one id per label (a switch, since MSVC has no computed goto) */
#define LEX_HANDLERS(X)                                                        \
    X(nul)                                                                     \
    X(high)                                                                    \
    X(ident)                                                                   \
    X(other)                                                                   \
    X(lsquare)                                                                 \
    X(rsquare)                                                                 \
    X(lparen)                                                                  \
    X(rparen)                                                                  \
    X(lbrace)                                                                  \
    X(rbrace)                                                                  \
    X(tilde)                                                                   \
    X(question)                                                                \
    X(semi)                                                                    \
    X(comma)                                                                   \
    X(period)                                                                  \
    X(amp)                                                                     \
    X(pipe)                                                                    \
    X(plus)                                                                    \
    X(minus)                                                                   \
    X(star)                                                                    \
    X(caret)                                                                   \
    X(equal)                                                                   \
    X(exclaim)                                                                 \
    X(hash)                                                                    \
    X(colon)                                                                   \
    X(less)                                                                    \
    X(greater)                                                                 \
    X(percent)                                                                 \
    X(slash)                                                                   \
    X(dquote)                                                                  \
    X(squote)                                                                  \
    X(bslash)                                                                  \
    X(prefix)                                                                  \
    X(digit)                                                                   \
    X(space)

// NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): the ids index disp[]
enum LexHandler : uint8_t {
    LexHandlerNone,
#define X(n) LexHandler_##n,
    LEX_HANDLERS(X)
#undef X
};

#define LEX_CASE(n)                                                            \
    case LexHandler_##n:                                                       \
        goto l_##n;

#define DISPATCH()                                                             \
    do {                                                                       \
        STAT((uint8_t)s[p]);                                                   \
        switch (disp[(uint8_t)s[st = p]]) {                                    \
            LEX_HANDLERS(LEX_CASE)                                             \
        default:                                                               \
            goto l_other;                                                      \
        }                                                                      \
    } while (0)

#ifdef VLEX_STATS
unsigned long vlex_stat[512];
#define STAT(i) (vlex_stat[i]++)
#define STAT_T0() uint64_t t0_ = port::cycle_counter()
#define STAT_T1(i) (vlex_stat[i] += port::cycle_counter() - t0_)
static void lex_statistics_dump();
static common::AtExit lex_statistics_dump_exit{lex_statistics_dump};

static void lex_statistics_dump()
{
    fprintf(stderr,
            "intern: lookups %lu local-miss %lu long %lu global-ticks %lu\n",
            vlex_stat[310], vlex_stat[311], vlex_stat[312], vlex_stat[321]);
}
#else
#define STAT(i) ((void)0)
#define STAT_T0() ((void)0)
#define STAT_T1(i) ((void)0)
#endif

/* the slow handlers return to the fast loop */
#define NEXT() goto fast

#define EMIT(K)                                                                \
    do {                                                                       \
        t->off = (uint32_t)gap;                                                \
        t->len = (uint32_t)(p - gap);                                          \
        t->id = 0;                                                             \
        t->kind = (K);                                                         \
        t->flags = FLAGS();                                                    \
        t++;                                                                   \
        fl = 0;                                                                \
        gap = p;                                                               \
        NEXT();                                                                \
    } while (0)

/* punctuator of k logical characters ending before e */
#define PUNCT(k, K, e)                                                         \
    do {                                                                       \
        p = (e);                                                               \
        if (p - st != k) [[unlikely]]                                          \
            fl |= lex::LexTokenFlagSpliced;                                    \
        EMIT(K);                                                               \
    } while (0)

/* identifier body: the first character ends before p */
#define IDENT_REST()                                                           \
    do {                                                                       \
        p = lex::number_run_end(s, p);                                         \
        if (s[p] == '\\' || (uint8_t)s[p] >= 0x80) [[unlikely]]                \
            p = lex::identifier_end(s, p, &fl);                                \
    } while (0)

/* clean identifiers are interned after the token loop, see il[] */
#define EMIT_IDENT()                                                           \
    do {                                                                       \
        uint32_t i_ = 0;                                                       \
        if (lex::identifiers_not_interned)                                     \
            [[unlikely]];                                                      \
        else if (fl & lex::LexTokenFlagSpliced)                                \
            i_ = lex::identifier_dirty_intern(s, st, p);                       \
        else if (gap == st)                                                    \
            il[ni++] = (uint32_t)std::bit_cast<uintptr_t>(t);                  \
        else                                                                   \
            i_ = port::intern_fast(ic, s + st, p - st);                        \
        t->off = (uint32_t)gap;                                                \
        t->len = (uint32_t)(p - gap);                                          \
        t->id = i_;                                                            \
        t->kind = lex::LexTokenIdentifier;                                     \
        t->flags = FLAGS();                                                    \
        t++;                                                                   \
        fl = 0;                                                                \
        gap = p;                                                               \
        NEXT();                                                                \
    } while (0)
// NOLINTEND(cppcoreguidelines-macro-usage)

/* [lex.header]/2: whether the // or slash-star at `p` is in the <...> of an
   #include or a __has_include, and begins no comment ([impl.clang]).  The
   tokens before it are [first, end) */
static VNOINLINE bool in_header_name(const char *s, size_t p,
                                     const lex::Token *first,
                                     const lex::Token *end)
{
    if (end == first)
        return false;
    for (size_t c = end[-1].off + end[-1].len; c < p; c++)
        if (s[c] == '\n' || s[c] == '\r')
            return false;
    const lex::Token *t = end - 1;
    for (; t->kind != lex::LexTokenLess; t--)
        if (t == first || t->kind == lex::LexTokenGreater ||
            (t->flags & lex::LexTokenFlagLineStart))
            return false;
    if (t - first < 2)
        return false;
    const lex::Token *word = t - 1;
    const bool tested = word->kind == lex::LexTokenLeftParen;
    if (tested)
        word--;
    if (word->kind != lex::LexTokenIdentifier)
        return false;
    const std::string_view name(s + word->off, word->len);
    if (tested) {
        if (name != "__has_include" && name != "__has_include_next" &&
            name != "__has_embed")
            return false;
    } else if (word == first || word[-1].kind != lex::LexTokenHash ||
               (name != "include" && name != "include_next" &&
                name != "import" && name != "embed" &&
                name != "__include_macros")) {
        return false;
    }
    return s[p + strcspn(s + p, ">\r\n")] == '>';
}

static uint32_t tokenize_mode(const char *s, size_t n, lex::Token *out,
                              void *lex_scratch, bool digraphs)
{
    static std::array<uint8_t, 256> disp;
    size_t nb = n / 64 + 3, nblk = n / 64 + 1, p = 0, st = 0, q = 0, a = 0,
           b = 0, bad = 0;
    std::array<uint64_t *, LEX_MASK_COUNT> m;
    uint32_t *il = common::object_at<uint32_t>(
                 static_cast<uint64_t *>(lex_scratch) + LEX_MASK_COUNT * nb),
             ni = 0;
    unsigned fl = lex::LexTokenFlagLineStart, kind = 0;
    port::InternCache *ic = port::intern_local();
    lex::dialect_characters = {.mathematical = false, .universal_names = false};
    lex::Token *t = out;
    /*
	 * end of the last whitespace, comment or token: a token directly after
	 * a line splice starts at the splice, as in clang (it matters for
	 * __LINE__)
	 */
    size_t gap = 0;

    if (!std::atomic_ref<uint8_t>(disp[0]).load(std::memory_order_acquire))
        [[unlikely]] {
        static port::Mutex lock = PORT_MUTEX_INIT;

        port::mutex_lock(&lock);
        struct Row {
            const char *chars;
            LexHandler label;
        };
        static const auto map = std::to_array<Row>({
            {.chars = "[", .label = LexHandler_lsquare},
            {.chars = "]", .label = LexHandler_rsquare},
            {.chars = "(", .label = LexHandler_lparen},
            {.chars = ")", .label = LexHandler_rparen},
            {.chars = "{", .label = LexHandler_lbrace},
            {.chars = "}", .label = LexHandler_rbrace},
            {.chars = "~", .label = LexHandler_tilde},
            {.chars = "?", .label = LexHandler_question},
            {.chars = ";", .label = LexHandler_semi},
            {.chars = ",", .label = LexHandler_comma},
            {.chars = ".", .label = LexHandler_period},
            {.chars = "&", .label = LexHandler_amp},
            {.chars = "|", .label = LexHandler_pipe},
            {.chars = "+", .label = LexHandler_plus},
            {.chars = "-", .label = LexHandler_minus},
            {.chars = "*", .label = LexHandler_star},
            {.chars = "^", .label = LexHandler_caret},
            {.chars = "=", .label = LexHandler_equal},
            {.chars = "!", .label = LexHandler_exclaim},
            {.chars = "#", .label = LexHandler_hash},
            {.chars = ":", .label = LexHandler_colon},
            {.chars = "<", .label = LexHandler_less},
            {.chars = ">", .label = LexHandler_greater},
            {.chars = "%", .label = LexHandler_percent},
            {.chars = "/", .label = LexHandler_slash},
            {.chars = "\"", .label = LexHandler_dquote},
            {.chars = "'", .label = LexHandler_squote},
            {.chars = "\\", .label = LexHandler_bslash},
            {.chars = "LuUR", .label = LexHandler_prefix},
            {.chars = "0123456789", .label = LexHandler_digit},
            {.chars = " \t\v\f\n\r", .label = LexHandler_space},
        });

        /*
		 * Re-check under the lock: a second initialization would
		 * briefly point '"', '/', '\\' ... at l_other while another
		 * thread is already lexing with the table.
		 */
        if (!std::atomic_ref<uint8_t>(disp[0]).load(
                std::memory_order_relaxed)) {
            port::once(&lex::tables_once, lex::tables_init);
            lex::structure_tables_init();
            for (int c = 1; c < 256; c++) {
                if (c >= 0x80) {
                    disp[static_cast<size_t>(c)] = LexHandler_high;
                } else if (lex::identifier_byte_table[static_cast<size_t>(c)]) {
                    disp[static_cast<size_t>(c)] = LexHandler_ident;
                } else {
                    disp[static_cast<size_t>(c)] = LexHandler_other;
                }
            }
            for (auto i : map)
                for (const char *c = i.chars; *c; c++)
                    disp[static_cast<uint8_t>(*c)] = i.label;
            std::atomic_ref<uint8_t>(disp[0]).store(LexHandler_nul,
                                                    std::memory_order_release);
        }
        port::mutex_unlock(&lock);
    }

    for (int i = 0; i < LEX_MASK_COUNT; i++)
        m[static_cast<size_t>(i)] =
            static_cast<uint64_t *>(lex_scratch) + static_cast<size_t>(i) * nb;
    /*
	 * Masks are computed lazily, CHUNK blocks ahead of the window, so the
	 * bytes of comments (a third of kernel headers) are never classified:
	 * the handlers skip them with NEON searches.
	 */
    size_t cl_end = 0; /* blocks [.., cl_end) are classified */
    constexpr size_t CHUNK = 8;
    // NOLINTNEXTLINE(cppcoreguidelines-macro-usage): changes cl_end, in the loop that is measured
#define ENSURE(w)                                                              \
    do {                                                                       \
        if (w >= cl_end) [[unlikely]] {                                        \
            size_t f_ = (w) - 1 > cl_end && (w) > 0 ? (w) - 1 : cl_end;        \
            cl_end =                                                           \
                lex::blocks_classify(s, n, nblk, f_, f_ + CHUNK, m.data());    \
        }                                                                      \
    } while (0)

    if (lex::identifiers_not_interned == 2) [[unlikely]] {
        lex::blocks_classify(s, n, nblk, 0, nb, m.data());
        return 0;
    }
    for (size_t i = nblk; i < nb; i++)
        for (int j = 0; j < LEX_MASK_COUNT; j++) {
            if (j == LEX_MASK_HANDLER) {
                m[static_cast<size_t>(j)][i] = ~0ull;
            } else {
                m[static_cast<size_t>(j)][i] = 0;
            }
        }

    /*
	 * Structural pass over 64-byte windows: every token start in the
	 * window is computed at once from the masks, so consecutive tokens do
	 * not depend on each other and no branch depends on the token kind.
	 * At an X position (literal, comment, splice, ...) the handlers above
	 * take over for a token and come back here.
	 */
fast:
#ifdef VLEX_SCALAR
    DISPATCH(); /* reference build (test/fuzz/lexref.c): every token by its handler */
#endif
    if (gap != p) [[unlikely]]
        DISPATCH(); /* a token directly after a splice */
    ENSURE((p >> 6) + 1);
    {
        /* N: [A-Za-z0-9_$.], P: punctuator characters and '.' */
        const uint64_t n_value = lex::mask_window(m[LEX_MASK_IDENTIFIER], p),
                       w_value = lex::mask_window(m[LEX_MASK_WHITESPACE], p),
                       nl = lex::mask_window(m[LEX_MASK_NEWLINE], p);
        const uint64_t d = lex::mask_window(m[LEX_MASK_DIGIT], p),
                       p_value = lex::mask_window(m[LEX_MASK_PREFIX], p),
                       dot = n_value & p_value;
        const uint64_t pr = lex::mask_window(m[LEX_MASK_PAIR], p);
        /* the bits past the valid ones are an X: the window is 57..64 bytes */
        const unsigned valid = 64 - static_cast<unsigned>(p & 7);
        uint64_t x =
            lex::mask_window(m[LEX_MASK_HANDLER], p) | ~(~0ull >> (p & 7));
        /* pp-numbers: from a digit starting a run of [A-Za-z0-9_$.], or
		 * from a '.' before a digit, to the end of that run */
        const uint64_t a_value = (d & ~(n_value << 1)) | (dot & (d >> 1));
        const uint64_t num = (n_value & ~(n_value + a_value)) | a_value;
        const uint64_t idp = n_value & ~(num | p_value);
        const uint64_t ns = lex::mask_window(m[LEX_MASK_SIGN_NEXT], p);

        /*
		 * Left to the handlers (besides the X of lex_bytes_classify(), which has
		 * every ".." with ellipses, "..5" and "..\<newline>."):
		 * overlapping pairs (<<=, ->=) and a number before + or -: in
		 * 1e+5 the sign belongs to it (numbers before a sign are rare).
		 */
        x |= (pr & (pr >> 1)) | (ns & num);

        const uint64_t ids = idp & ~(idp << 1), nums = num & ~(num << 1);
        const uint64_t s_value = ids | nums | (p_value & ~num & ~(pr << 1));
        const uint64_t b_value = s_value | w_value | x;
        /* whitespace runs that contain a newline, filled to their end */
        const uint64_t nlf = (w_value & ~(w_value + nl)) | nl;
        const uint64_t sp = w_value << 1, sol = nlf << 1;
        unsigned int selected = 0;
        if (x) {
            selected = static_cast<unsigned>(std::countr_zero(x));
        } else {
            selected = 64;
        }
        const unsigned lim = selected; /* <= valid */
        const uint8_t *kt = lex::punctuator_kind_table.data();

#if defined(__aarch64__)
        __asm__(""
                : "+r"(kt)); /* in a register, not rematerialized per token */
#endif
        /*
		 * The token starts S and the token ends: boundaries after a
		 * non-blank byte.  Below lim they pair up. On x86 BSF
		 * finds the lowest set bit directly. Reverse the masks for CLZ on M1.
		 */
#if defined(__x86_64__)
        uint64_t rs = s_value, re = b_value & ~((w_value << 1) | 1);
#else
        uint64_t rs = common::vbits_reverse_u64(s_value);
        uint64_t re =
            common::vbits_reverse_u64(b_value & ~((w_value << 1) | 1));
#endif
        unsigned pend = fl;
        lex::Token *const t0 = t;

        /*
		 * No test of rs: when the starts run out, the next end is at
		 * or past lim (64 if there is none).
		 */
        for (;;) {
#if defined(__x86_64__)
            unsigned int selected_2 = 0;
            if (re) {
                selected_2 = static_cast<unsigned>(std::countr_zero(re));
            } else {
                selected_2 = 64;
            }
            const unsigned e = selected_2;
#else
            const auto e = static_cast<unsigned>(std::countl_zero(re));
#endif

            if (e >= lim)
                break; /* reaches X or past the window */

#if defined(__x86_64__)
            const auto o = static_cast<unsigned>(std::countr_zero(rs));
#else
            const unsigned o =
                (unsigned)std::countl_zero(static_cast<uint64_t>(rs));
#endif
            const size_t at = p + o;
            const unsigned f = ((sp >> o) & 1) * lex::LexTokenFlagSpaceBefore |
                               ((sol >> o) & 1) * lex::LexTokenFlagLineStart;
            uint16_t c01 = 0;

            memcpy(&c01, s + at, 2);
            /* kind without branches: ktab knows identifiers and numbers too */
            const unsigned kind2 = kt[c01];
            t->off = static_cast<uint32_t>(at);
            t->len = e - o;
            t->id = 0;
            t->kind = static_cast<uint8_t>(kind2);
            t->flags = static_cast<uint8_t>(f | pend);
            pend = 0;
#if defined(__aarch64__)
            /* Keep clang from introducing a second induction variable. */
            __asm__("" : "+r"(t));
#endif
            il[ni] = static_cast<uint32_t>(std::bit_cast<uintptr_t>(t));
            ni += kind2 == lex::LexTokenIdentifier;
            t++;

#if defined(__x86_64__)
            rs &= rs - 1;
            re &= re - 1;
#else
            rs ^= (1ull << 63) >> o;
            re ^= (1ull << 63) >> e;
#endif
        }
        fl = pend;
        if (t != t0) [[likely]] {
            /* the end of the last token */
            const auto last = static_cast<unsigned>(t[-1].off + t[-1].len - p);

            /*
			 * Only whitespace up to the X: take it and go to the
			 * handler, instead of a window that finds just that.
			 */
            if (lim < valid &&
                !(~w_value & (~0ull << last) & ~(~0ull << lim))) {
                if (lim > last)
                    fl |= lex::LexTokenFlagSpaceBefore |
                          (nl & (~0ull << last) & ~(~0ull << lim)
                               ? lex::LexTokenFlagLineStart
                               : 0);
                p = gap = p + lim;
                DISPATCH();
            }
            p = gap = p + last;
            goto fast;
        }
        if (s_value && static_cast<unsigned>(std::countr_zero(s_value)) < lim) {
            /* the first token needs a handler (or is longer than the window) */
            const auto o = static_cast<unsigned>(std::countr_zero(s_value));

            fl |= ((sp >> o) & 1) * lex::LexTokenFlagSpaceBefore |
                  ((sol >> o) & 1) * lex::LexTokenFlagLineStart;
            p = gap = p + o;
            DISPATCH();
        }
        /* whitespace, then an X or the next window */
        {
            unsigned int selected_3 = 0;
            if (~w_value) {
                selected_3 = static_cast<unsigned>(std::countr_zero(~w_value));
            } else {
                selected_3 = 64;
            }
            const unsigned o = selected_3; /* <= valid */

            if (o) {
                fl |= lex::LexTokenFlagSpaceBefore |
                      (nl & (o == 64 ? ~0ull : (1ull << o) - 1)
                           ? lex::LexTokenFlagLineStart
                           : 0);
                p = gap = p + o;
            }
            if (o >= valid)
                goto fast;
            DISPATCH();
        }
    }

l_ident:
    p++;
    IDENT_REST();
    EMIT_IDENT();
l_prefix:
    p++;
    IDENT_REST();
    if ((s[p] == '"' || s[p] == '\'' || s[p] == '\\') &&
        (q = lex::literal_prefixed_end(s, n, st, p, &fl, &kind))) [[unlikely]] {
        p = q;
        EMIT((uint8_t)kind);
    }
    EMIT_IDENT();
l_digit:
    p = lex::number_end(s, p + 1, &fl);
    EMIT(lex::LexTokenNumber);
l_space: /* only after a NUL or a splice the masks did not cover */
    fl |= lex::LexTokenFlagSpaceBefore |
          (s[p] == '\n' || s[p] == '\r' ? lex::LexTokenFlagLineStart : 0);
    gap = ++p;
    NEXT();
l_nul:
    if (p >= n)
        goto done;
    gap = ++p;
    fl |= lex::LexTokenFlagSpaceBefore;
    NEXT();
l_bslash:
    if ((q = lex::splice_length(s, p))) {
        p += q;
        NEXT();
    }
    if ((q = lex::identifier_extended_length(s, p, true))) {
        p = lex::identifier_end(s, p + q, &fl);
        EMIT_IDENT();
    }
    /* a well-formed one that may not start an identifier */
    q = lex::universal_character_name(s + p, SIZE_MAX).length;
    if (!q || (s[p + 1] != 'N' && !lex::identifier_characters.universal_names))
        q = 1;
    p += q;
    EMIT(lex::LexTokenUnknown);
l_dquote:
    q = lex::quoted_end(s, n, p, '"', &fl, &bad);
    kind = lex::LexTokenString;
    goto lit;
l_squote:
    if (s[a = lex::character_next(s, p)] == '\'') {
        q = 0;
        bad = a + 1;
        if (a != p + 1)
            fl |= lex::LexTokenFlagSpliced;
    } else {
        q = lex::quoted_end(s, n, p, '\'', &fl, &bad);
    }
    kind = lex::LexTokenCharacter;
lit:
    if (q) {
        p = q;
        EMIT((uint8_t)kind);
    }
    p = bad;
    EMIT(lex::LexTokenUnknown);
l_high:
    if ((q = lex::identifier_extended_length(s, p, true))) {
        p = lex::identifier_end(s, p + q, &fl);
        EMIT_IDENT();
    }
    p += lex::utf8_length(common::object_at<const uint8_t>(s) + p);
    EMIT(lex::LexTokenUnknown);
l_other:
    p++;
    EMIT(lex::LexTokenUnknown);

l_lsquare:
    PUNCT(1, lex::LexTokenLeftSquare, p + 1);
l_rsquare:
    PUNCT(1, lex::LexTokenRightSquare, p + 1);
l_lparen:
    PUNCT(1, lex::LexTokenLeftParen, p + 1);
l_rparen:
    PUNCT(1, lex::LexTokenRightParen, p + 1);
l_lbrace:
    PUNCT(1, lex::LexTokenLeftBrace, p + 1);
l_rbrace:
    PUNCT(1, lex::LexTokenRightBrace, p + 1);
l_tilde:
    PUNCT(1, lex::LexTokenTilde, p + 1);
l_question:
    PUNCT(1, lex::LexTokenQuestion, p + 1);
l_semi:
    PUNCT(1, lex::LexTokenSemicolon, p + 1);
l_comma:
    PUNCT(1, lex::LexTokenComma, p + 1);
l_period:
    a = lex::character_next(s, p);
    if (s[a] >= '0' && s[a] <= '9') {
        if (a != p + 1)
            fl |= lex::LexTokenFlagSpliced;
        p = lex::number_end(s, a + 1, &fl);
        EMIT(lex::LexTokenNumber);
    }
    if (s[a] == '.' && s[b = lex::character_next(s, a)] == '.')
        PUNCT(3, lex::LexTokenEllipsis, b + 1);
    PUNCT(1, lex::LexTokenPeriod, p + 1);
l_amp:
    a = lex::character_next(s, p);
    if (s[a] == '&')
        PUNCT(2, lex::LexTokenAmpersandAmpersand, a + 1);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenAmpersandEqual, a + 1);
    PUNCT(1, lex::LexTokenAmpersand, p + 1);
l_pipe:
    a = lex::character_next(s, p);
    if (s[a] == '|')
        PUNCT(2, lex::LexTokenPipePipe, a + 1);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenPipeEqual, a + 1);
    PUNCT(1, lex::LexTokenPipe, p + 1);
l_plus:
    a = lex::character_next(s, p);
    if (s[a] == '+')
        PUNCT(2, lex::LexTokenPlusPlus, a + 1);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenPlusEqual, a + 1);
    PUNCT(1, lex::LexTokenPlus, p + 1);
l_minus:
    a = lex::character_next(s, p);
    if (s[a] == '>')
        PUNCT(2, lex::LexTokenArrow, a + 1);
    if (s[a] == '-')
        PUNCT(2, lex::LexTokenMinusMinus, a + 1);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenMinusEqual, a + 1);
    PUNCT(1, lex::LexTokenMinus, p + 1);
l_star:
    a = lex::character_next(s, p);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenStarEqual, a + 1);
    PUNCT(1, lex::LexTokenStar, p + 1);
l_caret:
    a = lex::character_next(s, p);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenCaretEqual, a + 1);
    PUNCT(1, lex::LexTokenCaret, p + 1);
l_equal:
    a = lex::character_next(s, p);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenEqualEqual, a + 1);
    PUNCT(1, lex::LexTokenEqual, p + 1);
l_exclaim:
    a = lex::character_next(s, p);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenExclamationEqual, a + 1);
    PUNCT(1, lex::LexTokenExclamation, p + 1);
l_hash:
    a = lex::character_next(s, p);
    if (s[a] == '#')
        PUNCT(2, lex::LexTokenHashHash, a + 1);
    PUNCT(1, lex::LexTokenHash, p + 1);
l_colon:
    a = lex::character_next(s, p);
    if (s[a] == ':')
        PUNCT(2, lex::LexTokenColonColon, a + 1);
    if (s[a] == '>' && digraphs)
        PUNCT(2, lex::LexTokenRightSquare, a + 1);
    PUNCT(1, lex::LexTokenColon, p + 1);
l_less:
    a = lex::character_next(s, p);
    if (s[a] == '<') {
        if (s[b = lex::character_next(s, a)] == '=')
            PUNCT(3, lex::LexTokenLessLessEqual, b + 1);
        PUNCT(2, lex::LexTokenLessLess, a + 1);
    }
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenLessEqual, a + 1);
    if (s[a] == ':' && digraphs)
        PUNCT(2, lex::LexTokenLeftSquare, a + 1);
    if (s[a] == '%' && digraphs)
        PUNCT(2, lex::LexTokenLeftBrace, a + 1);
    PUNCT(1, lex::LexTokenLess, p + 1);
l_greater:
    a = lex::character_next(s, p);
    if (s[a] == '>') {
        if (s[b = lex::character_next(s, a)] == '=')
            PUNCT(3, lex::LexTokenGreaterGreaterEqual, b + 1);
        PUNCT(2, lex::LexTokenGreaterGreater, a + 1);
    }
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenGreaterEqual, a + 1);
    PUNCT(1, lex::LexTokenGreater, p + 1);
l_percent:
    a = lex::character_next(s, p);
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenPercentEqual, a + 1);
    if (s[a] == '>' && digraphs)
        PUNCT(2, lex::LexTokenRightBrace, a + 1);
    if (s[a] == ':' && digraphs) {
        b = lex::character_next(s, a);
        if (s[b] == '%' && s[q = lex::character_next(s, b)] == ':')
            PUNCT(4, lex::LexTokenHashHash, q + 1);
        PUNCT(2, lex::LexTokenHash, a + 1);
    }
    PUNCT(1, lex::LexTokenPercent, p + 1);
l_slash:
    a = lex::character_next(s, p);
    if ((s[a] == '*' || s[a] == '/') && lex::in_header_name(s, p, out, t))
        [[unlikely]]
        PUNCT(1, lex::LexTokenSlash, p + 1);
    if (s[a] == '*') {
        /* block comment: stops at its end, at backslashes (a splice in the end?) and at NULs */
        for (q = a + 1;; q++) {
            q = lex::lex_comment_end_find(s, q);
            if (q >= n) {
                /* unterminated: an error token */
                p = n;
                EMIT(lex::LexTokenUnknown);
            }
            if (s[q] == '*') {
                q += 2;
                break;
            }
            if (s[q] == '\\' && q - 1 > a && s[q - 1] == '*' &&
                s[b = lex::splices_skip(s, q)] == '/' && b != q) {
                q = b + 1;
                break;
            }
        }
        p = gap = q;
        fl |= lex::LexTokenFlagSpaceBefore;
        NEXT();
    }
    if (s[a] == '/') {
        /* line comment: up to an unspliced \n or \r */
        for (q = a + 1;;) {
            b = lex::lex_line_end_find(s, q);
            if (b >= n)
                break;
            if (!s[b]) {
                q = b + 1; /* NUL in the comment */
                continue;
            }
            size_t e = b;

            if (e > q && (s[e - 1] == '\r' || s[e - 1] == '\n') &&
                s[e - 1] != s[b])
                e--; /* second half of \r\n or \n\r */
            while (e > q && (s[e - 1] == ' ' || s[e - 1] == '\t' ||
                             s[e - 1] == '\v' || s[e - 1] == '\f'))
                e--;
            if (e == q || s[e - 1] != '\\' || !lex::splice_length(s, e - 1))
                break;
            q = b + 1;
            /* skip the other half of this splice's newline */
            if ((s[q] == '\n' || s[q] == '\r') && s[q] != s[b])
                q++;
        }
        size_t selected_4 = 0;
        if (b < n) {
            selected_4 = b;
        } else {
            selected_4 = n;
        }
        p = gap = selected_4;
        fl |= lex::LexTokenFlagSpaceBefore;
        NEXT();
    }
    if (s[a] == '=')
        PUNCT(2, lex::LexTokenSlashEqual, a + 1);
    PUNCT(1, lex::LexTokenSlash, p + 1);

done:
    t->off = static_cast<uint32_t>(n);
    t->len = 0;
    t->id = 0;
    t->kind = lex::LexTokenEof;
    t->flags = static_cast<uint8_t>(fl);
    /* intern the clean identifiers: no unpredictable branches left here */
    STAT_T0();
    if (!lex::identifiers_not_interned)
        lex::identifiers_intern(ic, s, out, il, ni);
    STAT_T1(320);
    return static_cast<uint32_t>(t - out);
}

uint32_t tokenize(const char *s, size_t n, lex::Token *out, void *lex_scratch)
{
    return lex::tokenize_mode(s, n, out, lex_scratch, true);
}

size_t token_spell(const char *s, const lex::Token *t, char *buf)
{
    size_t p = t->off, e = t->off + t->len, n = 0;

    if (!(t->flags & lex::LexTokenFlagSpliced)) {
        memcpy(buf, s + p, t->len);
        return t->len;
    }
    while (p < e) {
        size_t l = lex::splice_length(s, p);

        if (l) {
            p += l;
            continue;
        }
        if ((t->flags & lex::LexTokenFlagRawString) && s[p] == '"') {
            /* raw string body: splices are not removed */
            memcpy(buf + n, s + p, e - p);
            return n + (e - p);
        }
        buf[n++] = s[p++];
    }
    return n;
}

/* ---- token cache ---------------------------------------------------- */

/* this thread's files and tokens, never given back: the reservation in use, whose
   pages fault as they are written */
static thread_local common::Region region;

static void *region_allocate(size_t n)
{
    n = (n + 63) & ~static_cast<size_t>(63);
    if (lex::region.cap - lex::region.used < n) {
        size_t size = std::max(size_t{64} << 20, n);
        void *p = port::vaddress_reserve(size);
        if (!p)
            common::job_fail_errno("cannot reserve the lexer's memory");
        common::region_init(&lex::region, p, size,
                            "the lexer's memory is full");
    }
    return common::region_push(&lex::region, n, 64);
}

/* give back the unused tail of the last region_allocate() allocation */
static void region_trim(void *p, size_t used)
{
    auto start =
        static_cast<size_t>(static_cast<uint8_t *>(p) - lex::region.base);
    vregion_truncate(&lex::region,
                     start + ((used + 63) & ~static_cast<size_t>(63)));
}

/* The cache's token arrays and its files' bytes, each apart from the
   records that point at them: a process that ends after its job gives them
   back once its translation unit is preprocessed (lex::cache_contents_release).  The preprocessor's macros point into the tokens too
   (a body, a parameter list): nothing expands one after the parse.  The
   chunks are the process's, since a diagnostic may be printed, and what was
   given back asked for again, on another thread than the one that lexed (a
   code generation worker).  `owner`: the region of the thread that fills
   it; `stale`: how much of it was given back. */
struct ReleasableChunk {
    uint8_t *base;
    size_t size, stale;
    const common::Region *owner;
};
struct ReleasableMemory {
    std::array<ReleasableChunk, 1024> chunks;
    size_t count;
    port::Mutex lock;

    void *allocate(common::Region *filled, size_t n)
    {
        n = (n + 63) & ~static_cast<size_t>(63);
        if (filled->cap - filled->used < n) {
            size_t size = std::max(size_t{64} << 20, n);
            void *p = port::vaddress_reserve(size);
            if (!p)
                common::job_fail_errno("cannot reserve the lexer's memory");
            {
                VLOCK(lock);
                /* (a chunk past the last slot is kept, as all were before) */
                if (count < chunks.size())
                    chunks[count++] = {.base = static_cast<uint8_t *>(p),
                                       .size = size,
                                       .stale = 0,
                                       .owner = filled};
            }
            common::region_init(filled, p, size, "the lexer's memory is full");
        }
        return common::region_push(filled, n, 64);
    }
    /* every thread's chunks given back; `mine`: this thread's region,
       whose last chunk goes on being filled.  Another thread's chunk goes
       whole (its region is not read: the thread may be gone); what that
       thread puts there later counts as given back too, and is made again
       when asked for. */
    void release(const common::Region *mine)
    {
        VLOCK(lock);
        for (size_t i = 0; i < count; i++) {
            ReleasableChunk &chunk = chunks[i];
            size_t used = chunk.size;
            if (chunk.owner == mine && chunk.base == mine->base)
                used = mine->used;
            /* whole pages: the last one, partly used, stays (and whatever
               comes next goes on in it) */
            used &= ~(port::page_size() - 1);
            if (used <= chunk.stale)
                continue;
            port::vaddress_drop(chunk.base + chunk.stale, used - chunk.stale);
            /* a reader that nothing restores for is a report in the
               sanitizer build, not zeroes (this thread's: another's may
               be in a read(2) into its own) */
            if (chunk.owner == mine)
                common::asan_poison(chunk.base + chunk.stale,
                                    used - chunk.stale);
            chunk.stale = used;
        }
    }
    /* `at` is in a chunk */
    bool holds(const void *at)
    {
        const auto *byte = static_cast<const uint8_t *>(at);
        VLOCK(lock);
        for (size_t i = 0; i < count; i++)
            if (byte >= chunks[i].base &&
                byte < chunks[i].base + chunks[i].size)
                return true;
        return false;
    }
    /* `at` was given back, by any thread */
    bool stale(const void *at)
    {
        const auto *byte = static_cast<const uint8_t *>(at);
        VLOCK(lock);
        for (size_t i = 0; i < count; i++)
            if (byte >= chunks[i].base &&
                byte < chunks[i].base + chunks[i].stale)
                return true;
        return false;
    }
};
/* give back the unused tail of the last allocation of `filled` */
static void releasable_trim(common::Region *filled, void *p, size_t used)
{
    auto start = static_cast<size_t>(static_cast<uint8_t *>(p) - filled->base);
    vregion_truncate(filled, start + ((used + 63) & ~static_cast<size_t>(63)));
}
static thread_local common::Region token_region;

size_t memory_kept()
{
    return lex::region.used + lex::token_region.used;
}

static ReleasableMemory token_memory = {
    .chunks = {}, .count = 0, .lock = PORT_MUTEX_INIT};
static thread_local common::Region byte_region;
static ReleasableMemory byte_memory = {
    .chunks = {}, .count = 0, .lock = PORT_MUTEX_INIT};
/* one thread at a time makes again what was given back */
static port::Mutex restore_lock = PORT_MUTEX_INIT;

std::atomic<bool> contents_given_back;

static bool byte_memory_holds(const char *s)
{
    return lex::byte_memory.holds(s);
}

void cache_contents_release()
{
    /* an identifier's spelling is where it was first lexed, in a file's
       bytes (port/intern.h) */
    port::intern_spellings_keep(byte_memory_holds);
    lex::contents_given_back.store(true, std::memory_order_relaxed);
    lex::token_memory.release(&lex::token_region);
    lex::byte_memory.release(&lex::byte_region);
}

static thread_local void *scratch;
static thread_local size_t scratch_bytes;

/*
 * The file's bytes, read into the arena with 128 zero bytes after them (the
 * lexer reads ahead).  read() beats mmap here: no mapping per file, no
 * second mapping for files whose last page has no slack, fewer faults.
 * Returns the bytes actually read (the file may have shrunk meanwhile).
 */
static char *file_read(int fd, size_t size, size_t *got)
{
    char *b = static_cast<char *>(
        lex::byte_memory.allocate(&lex::byte_region, size + 128));
    size_t n = 0;

    port::vaddress_touch(b, size);
    while (n < size) {
        ptrdiff_t r = port::file_read_bytes(fd, b + n, size - n);

        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        n += static_cast<size_t>(r);
    }
    memset(b + n, 0, 128);
    /* a UTF-8 byte order mark is not text (clang skips it): blanks keep the columns */
    if (n >= 3 && static_cast<unsigned char>(b[0]) == 0xef &&
        static_cast<unsigned char>(b[1]) == 0xbb &&
        static_cast<unsigned char>(b[2]) == 0xbf)
        b[0] = b[1] = b[2] = ' ';
    *got = n;
    return b;
}

/* st is of the file f was read from, unchanged */
static bool unchanged_file(const lex::File *f, const port::FileStat &st)
{
    return f->modified != 0 && port::mode_is_regular(st.st_mode) &&
           st.st_dev == f->dev && st.st_ino == f->ino &&
           static_cast<uint64_t>(st.st_size) == f->size &&
           static_cast<uint64_t>(st.st_mtim.tv_sec) * 1000000000u +
                   static_cast<uint64_t>(st.st_mtim.tv_nsec) ==
               f->modified;
}

/* the file at f's path is the one f was read from, unchanged: fd open.
   The path is asked before it is opened: what has become a FIFO since
   would block the open; and the open file again, as the path may have
   changed in between. */
static int unchanged_file_open(const lex::File *f)
{
    port::FileStat st = {};
    if (port::path_stat(f->path, &st) || !lex::unchanged_file(f, st))
        return -1;
    int fd = -1;
    do
        fd = port::file_open_read(f->path);
    while (fd < 0 && errno == EINTR);
    if (fd < 0)
        return -1;
    st = {};
    if (!port::file_stat(fd, &st) && lex::unchanged_file(f, st))
        return fd;
    port::file_close(fd);
    return -1;
}

bool file_bytes_restore(const lex::File *f, const uint32_t *line_ends,
                        uint32_t line_end_count)
{
    if (!f || !f->src)
        return true;
    VLOCK(lex::restore_lock);
    if (!lex::byte_memory.stale(f->src))
        return !f->text_lost;
    /* const_cast: the lexer's own record of the file, whose bytes it read
       and gave back */
    auto *file = const_cast<lex::File *>(f);
    int fd = lex::unchanged_file_open(f);
    size_t got = 0;
    char *b = nullptr;
    if (fd >= 0) {
        b = lex::file_read(fd, f->size, &got);
        port::file_close(fd);
    }
    if (got != f->size) {
        /* (changed while it was read again, too) */
        if (!b)
            b = static_cast<char *>(lex::byte_memory.allocate(
                &lex::byte_region, size_t{f->size} + 128));
        memset(b, ' ', f->size);
        /* (before another thread can see the text) */
        for (uint32_t i = 0; i < line_end_count; i++)
            if (line_ends[i] < f->size)
                b[line_ends[i]] = '\n';
        file->text_lost = true;
    }
    memset(b + f->size, 0, 128);
    file->src = b;
    return !f->text_lost;
}

/* open + read: the file's bytes in this thread's arena, false if unreadable */
static bool source_read(const char *path, const char **src, size_t *size,
                        uint64_t *id)
{
    port::FileStat st{};
    int fd = 0;

    do
        fd = port::file_open_read(path);
    while (fd < 0 && errno == EINTR);
    if (fd < 0)
        return false;
    if (port::file_stat(fd, &st) || !port::mode_is_regular(st.st_mode) ||
        st.st_size >= (1ll << 31)) {
        port::file_close(fd);
        return false;
    }
    *src = lex::file_read(fd, static_cast<size_t>(st.st_size), size);
    id[0] = st.st_dev;
    id[1] = st.st_ino;
    id[2] = static_cast<uint64_t>(st.st_size);
    id[3] = static_cast<uint64_t>(st.st_mtim.tv_sec) * 1000000000u +
            static_cast<uint64_t>(st.st_mtim.tv_nsec);
    port::file_close(fd);
    return true;
}

/* lex src (from lex_source_read) into f, tokens in this thread's arena;
   `cached`: the cache's own lexing of a file as it is, whose tokens
   cache_contents_release gives back and file_tokens_restore makes again */
static void source_tokenize_mode(lex::File *f, const char *src, size_t size,
                                 bool digraphs, bool cached = false)
{
    size_t need = lex::scratch_size(size);
    lex::Token *tok = nullptr;

    if (need > lex::scratch_bytes) {
        if (lex::scratch)
            port::memory_unmap(lex::scratch, lex::scratch_bytes);
        if (need < (1u << 20)) {
            lex::scratch_bytes = (1u << 20);
        } else {
            lex::scratch_bytes = need * 2;
        }
        lex::scratch = port::memory_map(lex::scratch_bytes);
        if (lex::scratch == nullptr)
            common::out_of_memory();
    }
    size_t room = (size + 2) * sizeof(lex::Token);
    if (cached)
        tok = static_cast<lex::Token *>(
            lex::token_memory.allocate(&lex::token_region, room));
    else
        tok = static_cast<lex::Token *>(lex::region_allocate(room));
    f->src = src;
    f->size = static_cast<uint32_t>(size);
    f->ntok = lex::tokenize_mode(src, size, tok, lex::scratch, digraphs);
    f->tok = tok;
    f->dialect_characters = lex::dialect_characters;
    if (cached)
        lex::releasable_trim(&lex::token_region, tok,
                             (f->ntok + 1) * sizeof(lex::Token));
    else
        lex::region_trim(tok, (f->ntok + 1) * sizeof(lex::Token));
}

void file_tokens_restore(const lex::File *f)
{
    if (!f->tok)
        return;
    /* (they are lexed from its bytes) */
    lex::file_bytes_restore(f, nullptr, 0);
    VLOCK(lex::restore_lock);
    if (!lex::token_memory.stale(f->tok))
        return;
    /* const_cast: the lexer's own record of the file, whose tokens it made
       and gave back */
    lex::source_tokenize_mode(const_cast<lex::File *>(f), f->src, f->size, true,
                              true);
}

static void source_tokenize(lex::File *f, const char *src, size_t size)
{
    lex::source_tokenize_mode(f, src, size, true);
}

const lex::File *file_from_text(const char *path, const char *text, size_t size)
{
    auto *f = static_cast<lex::File *>(lex::region_allocate(sizeof(lex::File)));
    auto *src = static_cast<char *>(lex::region_allocate(size + 256));

    memset(f, 0, sizeof(*f));
    memcpy(src, text, size);
    memset(src + size, 0, 256);
    f->path = path;
    lex::source_tokenize(f, src, size);
    return f;
}

/* Strict C90 uses private tokens; never change the shared cached file.
 * Retain source bytes and offsets, including digraph-looking text in strings
 * and comments and the spacing of adjacent tokens used by stringization. */
const lex::File *file_without_digraphs(const lex::File *f)
{
    auto *nf =
        static_cast<lex::File *>(lex::region_allocate(sizeof(lex::File)));

    memset(nf, 0, sizeof(*nf));
    nf->path = f->path;
    nf->dev = f->dev;
    nf->ino = f->ino;
    nf->modified = f->modified;
    lex::source_tokenize_mode(nf, f->src, f->size, false);
    return nf;
}

/* whether t is a name or number with a "$" in it */
static bool dollar_divides(const char *src, const lex::Token &t)
{
    return !(t.flags & lex::LexTokenFlagSpliced) &&
           (t.kind == lex::LexTokenIdentifier ||
            t.kind == lex::LexTokenNumber) &&
           memchr(src + t.off, '$', t.len) != nullptr;
}

const lex::File *file_identifier_characters(const lex::File *f,
                                            IdentifierCharacters allowed,
                                            bool digraphs)
{
    if (!(f->dialect_characters.mathematical && allowed.mathematical) &&
        !(f->dialect_characters.universal_names && !allowed.universal_names))
        return f;
    auto *nf =
        static_cast<lex::File *>(lex::region_allocate(sizeof(lex::File)));
    *nf = {
        .path = f->path, .dev = f->dev, .ino = f->ino, .modified = f->modified};
    lex::identifier_characters = allowed;
    lex::source_tokenize_mode(nf, f->src, f->size, digraphs);
    lex::identifier_characters = usual_characters;
    return nf;
}

const lex::File *file_dollars_split(const lex::File *f)
{
    uint32_t extra = 0;
    for (uint32_t i = 0; i < f->ntok; i++)
        if (lex::dollar_divides(f->src, f->tok[i]))
            extra += f->tok[i].len;
    if (!extra)
        return f;
    auto *split =
        static_cast<lex::File *>(lex::region_allocate(sizeof(lex::File)));
    auto *out = static_cast<lex::Token *>(
        lex::region_allocate((f->ntok + extra + 1) * sizeof(lex::Token)));
    uint32_t n = 0;
    for (uint32_t i = 0; i <= f->ntok; i++) {
        lex::Token t = f->tok[i];
        if (!lex::dollar_divides(f->src, t)) {
            out[n++] = t;
            continue;
        }
        for (uint32_t end = t.off + t.len; t.off < end; t.off += t.len) {
            const char *s = f->src + t.off;
            t.len = 1;
            t.id = 0;
            t.kind = lex::LexTokenUnknown;
            if (*s != '$') {
                while (t.off + t.len < end && s[t.len] != '$')
                    t.len++;
                t.kind = lex::LexTokenNumber;
                if (*s < '0' || *s > '9') {
                    t.kind = lex::LexTokenIdentifier;
                    t.id = port::intern_copy(s, t.len);
                }
            }
            out[n++] = t;
            t.flags &= static_cast<uint8_t>(
                ~(lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore));
        }
    }
    *split = {.path = f->path,
              .src = f->src,
              .size = f->size,
              .ntok = n - 1,
              .tok = out,
              .dev = f->dev,
              .ino = f->ino,
              .dialect_characters = f->dialect_characters,
              .modified = f->modified};
    return split;
}

static bool file_load(lex::File *f, const char *path, uint64_t *sm)
{
    const char *src = nullptr;
    size_t size = 0;

    std::array<uint64_t, 4> id;

    if (!lex::source_read(path, &src, &size, id.data()))
        return false;
    f->dev = id[0];
    f->ino = id[1];
    f->modified = id[3];
    sm[0] = id[2];
    sm[1] = id[3];
    lex::source_tokenize_mode(f, src, size, true, true);
    return true;
}

/* benchmarking: lex path as lex_file_get() would, without the cache (leaks) */
int file_load_uncached(const char *path, lex::File *f)
{
    std::array<uint64_t, 2> sm;

    return lex::file_load(f, path, sm.data());
}

/*
 * Cache entry states.  QUEUED: waiting for an I/O thread (lex_file_prefetch);
 * READING: an I/O thread has it; READ: bytes in f.src, not lexed; LOADING:
 * a lexing thread has it; OK / MISSING: final.
 */
static constexpr int LexCacheQueued = 0, LexCacheReading = 1, LexCacheRead = 2,
                     LexCacheLoading = 3, LexCacheOk = 4, LexCacheMissing = 5;

struct CacheEntry {
    lex::File f;
    lex::CacheEntry
        *next; /* the bucket's chain, newest first; set before publication */
    uint32_t hash, len;
    std::atomic<int> state;
    std::atomic<uint32_t>
        epoch; /* the cache epoch this entry was last known to match the file system in */
    std::atomic<int>
        dead; /* found changed: later lookups skip it (the file is read again) */
    std::atomic<int>
        racy; /* modified just before it was read: checked at every lookup (below) */
    std::array<uint64_t, 2> sm; /* size and mtime (ns) of the file as read */
};

static inline const char *cache_path(const lex::CacheEntry *p)
{
    return common::object_at<const char>(p + 1);
}

/*
 * Validation.  A cache epoch is a generation of the caches; a final entry of
 * an older one is checked once (a stat: file identity,
 * size, mtime; for a missing file, that it is still missing) before it is
 * used again.  A changed entry is marked dead and read afresh (old entries
 * stay allocated: pointers into them stay valid).  The directory and include
 * caches check the same epoch.
 */
static std::atomic<uint32_t> cache_epoch = 1;

uint32_t vcache_epoch()
{
    return std::atomic_load_explicit(&cache_epoch, std::memory_order_acquire);
}

void cache_epoch_advance()
{
    std::atomic_fetch_add_explicit(&cache_epoch, 1, std::memory_order_acq_rel);
}

static bool entry_fresh(const lex::CacheEntry *e, int st)
{
    port::FileStat s{};

    if (port::path_stat(lex::cache_path(e), &s))
        return st == lex::LexCacheMissing;
    if (st != lex::LexCacheOk)
        return false; /* it exists now */
    return port::mode_is_regular(s.st_mode) && s.st_dev == e->f.dev &&
           s.st_ino == e->f.ino &&
           static_cast<uint64_t>(s.st_size) == e->sm[0] &&
           static_cast<uint64_t>(s.st_mtim.tv_sec) * 1000000000u +
                   static_cast<uint64_t>(s.st_mtim.tv_nsec) ==
               e->sm[1];
}

/*
 * Chained, never full: every probed path (missing ones too) gets an entry,
 * and a long batch (v++ --batch) probes far more than any table size.
 */
constexpr auto LEX_CACHE_TABLE_BITS = 16;
static std::array<std::atomic<lex::CacheEntry *>, 1u << LEX_CACHE_TABLE_BITS>
    cache_table;

/* the entry for path, inserted in state st0 if absent (*ins set then) */
static lex::CacheEntry *cache_entry_get(const char *path, size_t len, int st0,
                                        bool *ins)
{
    uint32_t h = port::intern_hash(path, len);
    std::atomic<lex::CacheEntry *> *b =
        &lex::cache_table[h >> (32 - LEX_CACHE_TABLE_BITS)];
    lex::CacheEntry *head =
                        std::atomic_load_explicit(b, std::memory_order_acquire),
                    *seen = nullptr, *mine = nullptr;

    *ins = false;
    for (;;) {
        for (lex::CacheEntry *e = head; e != seen; e = e->next)
            if (e->hash == h && e->len == len &&
                !memcmp(lex::cache_path(e), path, len) &&
                !std::atomic_load_explicit(&e->dead, std::memory_order_relaxed))
                return e; /* mine, if allocated, is wasted arena space: rare */
        if (!mine) {
            mine = static_cast<lex::CacheEntry *>(
                lex::region_allocate(sizeof(*mine) + len + 1));
            memset(static_cast<void *>(mine), 0, sizeof(*mine));
            mine->hash = h;
            mine->len = static_cast<uint32_t>(len);
            memcpy(common::object_at<char>(mine + 1), path, len);
            common::object_at<char>(mine + 1)[len] = 0;
            mine->f.path = common::object_at<char>(mine + 1);
            std::atomic_store_explicit(&mine->state, st0,
                                       std::memory_order_relaxed);
            std::atomic_store_explicit(&mine->epoch, lex::vcache_epoch(),
                                       std::memory_order_relaxed);
        }
        mine->next = head;
        seen = head; /* scanned: only entries pushed after it are new */
        if (std::atomic_compare_exchange_strong_explicit(
                b, &head, mine, std::memory_order_acq_rel,
                std::memory_order_acquire)) {
            *ins = true;
            return mine;
        }
    }
}

static bool cache_entry_claim(lex::CacheEntry *e, int from, int to)
{
    return std::atomic_compare_exchange_strong_explicit(
        &e->state, &from, to, std::memory_order_acq_rel,
        std::memory_order_acquire);
}

/*
 * Racy entries.  Within one build (one epoch) a cached file is trusted
 * without a stat, which holds for sources and headers; but a configure script
 * writes conftest.c, compiles it, rewrites it and compiles again, all in one
 * process group (zlib's ./configure through the vcc shim: the second compile
 * got the first file's bytes).  So, as git's racy-index rule: a file whose
 * mtime was less than LEX_RACY_NANOSECONDS before it was read may still be
 * being written, and every lookup checks it (a stat) until it is older; a
 * changed one is read again.  Files that old trees and generated headers
 * consist of are never racy, so a kernel build pays nothing.
 */
constexpr auto LEX_RACY_NANOSECONDS = 3000000000ull;

static uint64_t now_nanoseconds()
{
    return static_cast<uint64_t>(port::wall_seconds() * 1e9);
}

/* the entry that this thread reads the file for: a job that ends meanwhile
   leaves it to the next that asks for the file */
static thread_local lex::CacheEntry *entry_loading;

void file_load_abandon()
{
    lex::CacheEntry *e = lex::entry_loading;

    lex::entry_loading = nullptr;
    if (e)
        std::atomic_store_explicit(&e->state, lex::LexCacheQueued,
                                   std::memory_order_release);
}

static void cache_entry_publish(lex::CacheEntry *e, bool ok)
{
    lex::entry_loading = nullptr;
    if (ok && e->sm[1] + LEX_RACY_NANOSECONDS > lex::now_nanoseconds())
        std::atomic_store_explicit(&e->racy, 1, std::memory_order_relaxed);
    std::atomic_store_explicit(&e->state,
                               ok ? lex::LexCacheOk : lex::LexCacheMissing,
                               std::memory_order_release);
}

static size_t literal_or_comment_skip(const char *s, size_t n, size_t i);

/* R, LR, uR, UR or u8R */
static bool raw_prefix(const char *s, size_t len)
{
    if (!len || s[len - 1] != 'R')
        return false;
    if (len == 1)
        return true;
    if (len == 2)
        return s[0] == 'L' || s[0] == 'u' || s[0] == 'U';
    return len == 3 && s[0] == 'u' && s[1] == '8';
}

/* the next raw string literal at or after *i: its body [*from, *to), which
 * phase 1's replacements do not reach ([lex.pptoken]: they are reverted) */
static bool raw_string_next(const char *s, size_t n, size_t *i, size_t *from,
                            size_t *to)
{
    while (*i < n) {
        size_t q = *i, bad = 0;

        if (lex::identifier_byte_table[static_cast<uint8_t>(s[q])]) {
            size_t e = lex::number_run_end(s, q);

            if (e < n && s[e] == '"' && lex::raw_prefix(s + q, e - q)) {
                size_t end = lex::raw_string_end(s, n, e, &bad);

                if (end) {
                    *from = e + 1;
                    *to = end;
                    *i = end;
                    return true;
                }
                *i = bad; /* not scanned again from inside */
                continue;
            }
            /* a digit separator does not start a character literal */
            if (s[q] >= '0' && s[q] <= '9')
                while (
                    e + 1 < n && s[e] == '\'' &&
                    lex::identifier_byte_table[static_cast<uint8_t>(s[e + 1])])
                    e = lex::number_run_end(s, e + 1);
            *i = e;
        } else if (s[q] == '/' || s[q] == '"' || s[q] == '\'') {
            *i = lex::literal_or_comment_skip(s, n, q);
        } else {
            *i = q + 1;
        }
    }
    *from = n;
    *to = n;
    return false;
}

const lex::File *file_trigraphs_replace(const lex::File *f, bool raw_strings)
{
    static constexpr std::string_view from = "=/'()!<>-";
    static constexpr std::string_view to = "#\\^[]|{}~";
    const char *s = f->src,
               *q = static_cast<const char *>(memmem(s, f->size, "??", 2));
    size_t n = f->size, o = 0;
    char *b = nullptr;
    lex::File *nf = nullptr;

    while (q && (q + 2 >= s + n || !strchr(from.data(), q[2]) || !q[2]))
        q = static_cast<const char *>(
            q + 1 < s + n
                ? memmem(q + 1, static_cast<size_t>(s + n - q - 1), "??", 2)
                : nullptr);
    if (!q)
        return f;
    b = static_cast<char *>(lex::region_allocate(n + 128));
    size_t scan = 0, raw = n, raw_to = n;

    if (raw_strings && memmem(s, n, "R\"", 2))
        lex::raw_string_next(s, n, &scan, &raw, &raw_to);
    for (size_t i = 0; i < n; i++) {
        const char *t = nullptr;

        if (i >= raw_to && raw_to < n)
            lex::raw_string_next(s, n, &scan, &raw, &raw_to);
        if ((i < raw || i >= raw_to) && s[i] == '?' && i + 2 < n &&
            s[i + 1] == '?' && s[i + 2] &&
            (t = strchr(from.data(), s[i + 2]))) {
            b[o++] = to[static_cast<size_t>(t - from.data())];
            i += 2;
        } else {
            b[o++] = s[i];
        }
    }
    memset(b + o, 0, 128);
    nf = static_cast<lex::File *>(lex::region_allocate(sizeof(*nf)));
    memset(nf, 0, sizeof(*nf));
    nf->path = f->path;
    nf->dev = f->dev;
    nf->ino = f->ino;
    lex::source_tokenize(nf, b, o);
    return nf;
}

static bool character_is_alphanumeric(char ch)
{
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') ||
           (ch >= 'A' && ch <= 'Z') || ch == '_';
}

/* end of the comment or literal at s[i] (s[i] is '/' or a quote), i + 1 if neither */
static size_t literal_or_comment_skip(const char *s, size_t n, size_t i)
{
    if (s[i] == '/' && i + 1 < n && s[i + 1] == '/') {
        while (i < n && s[i] != '\n') {
            if (s[i] == '\\' && i + 1 < n) {
                i += 2;
            } else {
                i += 1;
            }
        }
        return i;
    }
    if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') {
        const char *e =
            static_cast<const char *>(memmem(s + i + 2, n - i - 2, "*/", 2));

        if (e) {
            return static_cast<size_t>(e - s) + 2;
        }
        return n;
    }
    if (s[i] == '"' || s[i] == '\'') {
        char q = s[i++];

        while (i < n && s[i] != q && s[i] != '\n') {
            if (s[i] == '\\' && i + 1 < n) {
                i += 2;
            } else {
                i += 1;
            }
        }
        if (i < n) {
            return i + 1;
        }
        return n;
    }
    return i + 1;
}

const lex::File *file_digit_separators_join(const lex::File *f,
                                            IdentifierCharacters allowed)
{
    const char *s = f->src;
    size_t n = f->size, i = 0;
    bool any = false;
    char *b = nullptr;
    lex::File *nf = nullptr;

    /* quick: a ' between two alphanumerics somewhere at all */
    for (const char *q = static_cast<const char *>(memchr(s, '\'', n)); q;
         q = static_cast<const char *>(
             memchr(q + 1, '\'', static_cast<size_t>(s + n - q - 1))))
        if (q > s && q + 1 < s + n && lex::character_is_alphanumeric(q[-1]) &&
            lex::character_is_alphanumeric(q[1])) {
            /* only inside a pp-number: the run of [A-Za-z0-9_.'] before it starts with a
               digit (0x8000'0000), not a letter (the don't of a comment: C++ headers are
               full of them, and a copy is lexed twice) */
            const char *r = q;

            while (r > s && (lex::character_is_alphanumeric(r[-1]) ||
                             r[-1] == '.' || r[-1] == '\''))
                r--;
            if ((*r >= '0' && *r <= '9') ||
                (*r == '.' && r + 1 < q && r[1] >= '0' && r[1] <= '9')) {
                any = true;
                break;
            }
        }
    if (!any)
        return f;
    b = static_cast<char *>(lex::region_allocate(n + 128));
    memcpy(b, s, n);
    memset(b + n, 0, 128);
    any = false;
    while (i < n) {
        char ch = s[i];
        size_t j = 0;

        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_') {
            for (j = i; j < n && lex::character_is_alphanumeric(s[j]); j++)
                ;
            /* a raw string literal: no quote or comment is one inside it */
            if (j < n && s[j] == '"' && lex::raw_prefix(s + i, j - i)) {
                size_t bad = 0, end = lex::raw_string_end(s, n, j, &bad);

                j = end;
                if (!end)
                    j = bad; /* not scanned again from inside */
            }
        } else if ((ch >= '0' && ch <= '9') ||
                   (ch == '.' && i + 1 < n && s[i + 1] >= '0' &&
                    s[i + 1] <= '9')) {
            /* a pp-number: its separators (' between alphanumerics) become
               digits in the copy */
            for (j = i; j < n;) {
                if (lex::character_is_alphanumeric(s[j]) || s[j] == '.') {
                    if ((s[j] == 'e' || s[j] == 'E' || s[j] == 'p' ||
                         s[j] == 'P') &&
                        j + 1 < n && (s[j + 1] == '+' || s[j + 1] == '-'))
                        j++;
                    j++;
                } else if (s[j] == '\'' && j + 1 < n &&
                           lex::character_is_alphanumeric(s[j + 1])) {
                    b[j++] = '0';
                    any = true;
                    /* (0x0'e-1: the e is the separator's nondigit, which
                       takes no sign) */
                    if (lex::character_is_exponent(s[j]))
                        b[j++] = '0';
                } else {
                    break;
                }
            }
            i = j;
            continue;
        } else if (ch == '/' || ch == '"' || ch == '\'') {
            j = lex::literal_or_comment_skip(s, n, i);
        } else {
            j = i + 1;
        }
        i = j;
    }
    if (!any)
        return f;
    nf = static_cast<lex::File *>(lex::region_allocate(sizeof(*nf)));
    memset(nf, 0, sizeof(*nf));
    nf->path = f->path;
    nf->dev = f->dev;
    nf->ino = f->ino;
    /* (its bytes are the file's own, which may be given back and read again) */
    nf->modified = f->modified;
    /* the tokens of the copy, over the file's own bytes: the offsets are the
       same, and every spelling keeps its separators */
    lex::identifier_characters = allowed;
    lex::source_tokenize(nf, b, n);
    lex::identifier_characters = usual_characters;
    nf->src = s;
    return nf;
}

/* C89 (strict), as clang: two slashes still start a line comment, except when
 * a '*' follows them: then they keep the C89 meaning, a division and a block
 * comment.  The copy has a space between the two, so a column after them moves
 * by one. */
const lex::File *file_c89_convert(const lex::File *f)
{
    const char *s = f->src;
    size_t n = f->size, o = 0, i = 0, cnt = 0;
    char *b = nullptr;
    lex::File *nf = nullptr;

    if (!memmem(s, n, "//", 2))
        return f;
    for (const char *q = s; (q = static_cast<const char *>(memmem(
                                 q, static_cast<size_t>(s + n - q), "//", 2)));
         q++)
        cnt++;
    b = static_cast<char *>(lex::region_allocate(n + cnt + 128));
    cnt = 0;
    while (i < n) {
        char ch = s[i];
        size_t j = 0;

        if (ch == '/' && i + 2 < n && s[i + 1] == '/' && s[i + 2] == '*') {
            b[o++] = '/';
            b[o++] = ' ';
            i++;
            cnt++;
            continue;
        }
        if (ch == '/' || ch == '"' || ch == '\'') {
            j = lex::literal_or_comment_skip(s, n, i);
        } else {
            j = i + 1;
        }
        memcpy(b + o, s + i, j - i);
        o += j - i;
        i = j;
    }
    if (!cnt)
        return f;
    memset(b + o, 0, 128);
    nf = static_cast<lex::File *>(lex::region_allocate(sizeof(*nf)));
    memset(nf, 0, sizeof(*nf));
    nf->path = f->path;
    nf->dev = f->dev;
    nf->ino = f->ino;
    lex::source_tokenize(nf, b, o);
    return nf;
}

const lex::File *(*file_get_hook)(const char *path, size_t len);

/* forget every file (a new build): later lookups read and lex
 * again.  Old entries are not freed, so pointers into them stay valid. */
void cache_flush()
{
    for (auto &i : lex::cache_table)
        std::atomic_store_explicit(&i, nullptr, std::memory_order_release);
}

const lex::File *file_get(const char *path, size_t len)
{
    bool ins = false;
    lex::CacheEntry *e = nullptr;

    if (lex::file_get_hook != nullptr) [[unlikely]]
        return lex::file_get_hook(path, len);
    e = lex::cache_entry_get(path, len, lex::LexCacheLoading, &ins);

    if (ins) {
        lex::entry_loading = e;
        bool ok = lex::file_load(&e->f, lex::cache_path(e), e->sm.data());

        lex::cache_entry_publish(e, ok);
        if (ok) {
            return &e->f;
        }
        return nullptr;
    }
    for (int spin = 0;; spin++) {
        int st =
            std::atomic_load_explicit(&e->state, std::memory_order_acquire);

        if (st == lex::LexCacheOk || st == lex::LexCacheMissing) {
            uint32_t cur = lex::vcache_epoch();

            if ((std::atomic_load_explicit(&e->epoch,
                                           std::memory_order_relaxed) == cur) &&
                (!std::atomic_load_explicit(
                    &e->racy, std::memory_order_relaxed))) [[likely]] {
                if (st == lex::LexCacheOk) {
                    return &e->f;
                }
                return nullptr;
            }
            if (entry_fresh(
                    e, st)) { /* (no lock: threads that race each stat once) */
                if (std::atomic_load_explicit(&e->racy,
                                              std::memory_order_relaxed) &&
                    e->sm[1] + LEX_RACY_NANOSECONDS <= lex::now_nanoseconds())
                    std::atomic_store_explicit(
                        &e->racy, 0,
                        std::memory_order_relaxed); /* old enough now */
                std::atomic_store_explicit(&e->epoch, cur,
                                           std::memory_order_relaxed);
                if (st == lex::LexCacheOk) {
                    return &e->f;
                }
                return nullptr;
            }
            std::atomic_store_explicit(&e->dead, 1, std::memory_order_relaxed);
            return lex::file_get(path, len); /* a fresh entry, read now */
        }
        if (st == lex::LexCacheQueued &&
            lex::cache_entry_claim(e, lex::LexCacheQueued,
                                   lex::LexCacheLoading)) {
            /* not reached by the I/O threads yet: do it here */
            lex::entry_loading = e;
            bool ok = lex::file_load(&e->f, lex::cache_path(e), e->sm.data());

            lex::cache_entry_publish(e, ok);
            if (ok) {
                return &e->f;
            }
            return nullptr;
        }
        if (st == lex::LexCacheRead &&
            lex::cache_entry_claim(e, lex::LexCacheRead,
                                   lex::LexCacheLoading)) {
            lex::entry_loading = e;
            lex::source_tokenize_mode(&e->f, e->f.src, e->f.size, true, true);
            lex::cache_entry_publish(e, true);
            return &e->f;
        }
#if defined(__aarch64__)
        if (spin < 64)
            __asm__ volatile("yield");
        else
#elif defined(__x86_64__)
        if (spin < 64)
            __asm__ volatile("pause");
        else
#endif
            port::thread_yield();
    }
}

/*
 * Read-ahead.  open() is effectively serialized in the macOS kernel
 * (~6 us per file however many threads call it, and each extra thread only
 * adds contention), so a few I/O threads open and read files that will be
 * needed, and the lexing threads only lex.
 */
static constexpr int LexPrefetchThreads = 3;
static port::Mutex prefetch_queue_mutex = PORT_MUTEX_INIT;
static port::Cond prefetch_queue_condition = PORT_COND_INIT;
static lex::CacheEntry **prefetch_queue;
static size_t prefetch_queue_head, prefetch_queue_tail, prefetch_queue_capacity;

static void *prefetch_thread_run(void *arg)
{
    (void)arg;
    port::thread_prefer_interactive();
    for (;;) {
        lex::CacheEntry *e = nullptr;

        port::mutex_lock(&lex::prefetch_queue_mutex);
        while (lex::prefetch_queue_head == lex::prefetch_queue_tail)
            port::cond_wait(&lex::prefetch_queue_condition,
                            &lex::prefetch_queue_mutex);
        e = lex::prefetch_queue[lex::prefetch_queue_head++ %
                                lex::prefetch_queue_capacity];
        port::mutex_unlock(&lex::prefetch_queue_mutex);
        if (lex::cache_entry_claim(e, lex::LexCacheQueued,
                                   lex::LexCacheReading)) {
            const char *src = nullptr;
            size_t size = 0;

            std::array<uint64_t, 4> id;

            if (lex::source_read(lex::cache_path(e), &src, &size, id.data())) {
                e->f.dev = id[0];
                e->f.ino = id[1];
                e->f.modified = id[3];
                e->sm[0] = id[2];
                e->sm[1] = id[3];
                e->f.src = src;
                e->f.size = static_cast<uint32_t>(size);
                std::atomic_store_explicit(&e->state, lex::LexCacheRead,
                                           std::memory_order_release);
            } else {
                lex::cache_entry_publish(e, false);
            }
        }
    }
    /* not reached: the loop above never ends */
}

#define LEX_PREFETCH_STACK ((size_t)256 << 10)

static void prefetch_threads_start()
{
    const char *e = getenv("VLEX_IO_THREADS");
    int n = 0;
    if (e) {
        n = atoi(e);
    } else {
        n = lex::LexPrefetchThreads;
    }

    /* the threads only read files: a small stack, not the default 8 MiB
       of address space each */
    for (int i = 0; i < (n > 0 && n <= 32 ? n : lex::LexPrefetchThreads); i++) {
        port::Thread t{};

        port::thread_start(&t, LEX_PREFETCH_STACK, true,
                           lex::prefetch_thread_run, nullptr);
    }
}

static std::atomic<bool> prefetch_off;

void file_prefetch_set(bool on)
{
    lex::prefetch_off.store(!on, std::memory_order_relaxed);
}

void file_prefetch(const char *path, size_t len)
{
    static port::Once once = PORT_ONCE_INIT;
    bool ins = false;
    lex::CacheEntry *e = nullptr;

    if (lex::prefetch_off.load(std::memory_order_relaxed))
        return;
#ifdef __EMSCRIPTEN__
    return; /* no threads: the reader loads the file itself */
#endif
    e = lex::cache_entry_get(path, len, lex::LexCacheQueued, &ins);
    if (!ins)
        return;
    port::mutex_lock(&lex::prefetch_queue_mutex);
    if (lex::prefetch_queue_tail - lex::prefetch_queue_head ==
        lex::prefetch_queue_capacity) { /* grow, keeping FIFO order */
        size_t cap = 0;
        if (lex::prefetch_queue_capacity) {
            cap = 2 * lex::prefetch_queue_capacity;
        } else {
            cap = 4096;
        }
        auto **q = static_cast<lex::CacheEntry **>(
            malloc(cap * sizeof(lex::CacheEntry *)));

        for (size_t i = 0;
             i < lex::prefetch_queue_tail - lex::prefetch_queue_head; i++)
            q[i] = lex::prefetch_queue[(lex::prefetch_queue_head + i) %
                                       lex::prefetch_queue_capacity];
        lex::prefetch_queue_tail -= lex::prefetch_queue_head;
        lex::prefetch_queue_head = 0;
        free(lex::prefetch_queue);
        lex::prefetch_queue = q;
        lex::prefetch_queue_capacity = cap;
    }
    lex::prefetch_queue[lex::prefetch_queue_tail++ %
                        lex::prefetch_queue_capacity] = e;
    port::cond_signal(&lex::prefetch_queue_condition);
    port::mutex_unlock(&lex::prefetch_queue_mutex);
    port::once(&once, lex::prefetch_threads_start);
}

} // namespace lex
