/* vcc front end: literals: numbers, characters, strings */
#include "port/cpu.h"
#include <array>
#include <bit>
#include "common/attributes.h"
#include "common/literal.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

/* ---------------- literals ---------------- */

/* the type of an integer literal (C11 6.4.4.1p5) */
static inline cc::AstQualifiedType
literal_integer_type(cc::Context *c, uint64_t v, int l, bool u, bool dec)
{
    /* long: 64 bits, or 32 under LLP64 */
    uint64_t lmax = CC_LONG32(c) ? INT32_MAX : INT64_MAX,
             ulmax = CC_LONG32(c) ? UINT32_MAX : UINT64_MAX;

    if (l == 0 && !u && v <= INT32_MAX)
        return cc::type_basic(cc::AstTypeInt);
    if (l == 0 && (u || !dec) && v <= UINT32_MAX)
        return cc::type_basic(cc::AstTypeUnsignedInt);
    if (l <= 1 && !u && v <= lmax)
        return cc::type_basic(cc::AstTypeLong);
    if (l <= 1 && (u || !dec) && v <= ulmax)
        return cc::type_basic(cc::AstTypeUnsignedLong);
    if (!u && v <= INT64_MAX)
        return cc::type_basic(cc::AstTypeLongLong);
    if (l <= 1 && !CC_LONG32(c)) {
        return cc::type_basic(cc::AstTypeUnsignedLong);
    }
    return cc::type_basic(cc::AstTypeUnsignedLongLong);
}

static uint32_t literal_number_parse_text(cc::Context *c, const pp::Ptok *t,
                                          const char *s, size_t n);

/* a constant; the GNU suffix i (or j) makes it imaginary: 0 + v i */
static VNOINLINE uint32_t literal_number_parse_slow(cc::Context *c,
                                                    const pp::Ptok *t)
{
    char *tmp = VALLOCA(char, t->len + 1);
    size_t n = 0;
    const char *s = pp::token_spell(t, tmp, &n);
    char *joined = VALLOCA(char, n + 1);
    size_t m = 0;

    /* digit separators (1'000) do not take part in the value */
    for (size_t i = 0; i < n; i++)
        if (s[i] != '\'')
            joined[m++] = s[i];
    joined[m] = 0;
    s = joined;
    n = m;

    for (size_t k = n; k > 0 && strchr("fFlLuUiIjJ", s[k - 1]); k--) {
        if (strchr("iIjJ", s[k - 1])) {
            char *b = VALLOCA(char, n);
            uint32_t v = 0;

            memcpy(b, s, k - 1);
            memcpy(b + k - 1, s + k, n - k);
            v = cc::literal_number_parse_text(c, t, b, n - 1);
            return cc::complex_node_new(
                c, cc::type_complex(c, AST_NODE(v)->ty),
                cc::lowering_zero(c, AST_NODE(v)->ty, t->loc), v, t->loc);
        }
    }
    return cc::literal_number_parse_text(c, t, s, n);
}

/* -Wliteral-range: a constant that rounds to infinity, or to zero although a digit is not 0 */
static VNOINLINE VCOLD void
literal_range_warn(cc::Context *c, const pp::Ptok *t, const char *s, size_t k,
                   cc::AstQualifiedType ty, bool big)
{
    bool hex = k > 1 && s[0] == '0' && (s[1] | 32) == 'x';
    int kd = AST_TYPE_KIND(c, ty);
    bool q = cc::type_is_float128(c, ty);
    const char *lim = nullptr;
    pp::DiagRecord *d = nullptr;

    if (!big) {
        size_t i = 0;
        if (hex) {
            i = 2;
        } else {
            i = 0;
        }
        bool nz = false;

        for (; i < k && (hex ? (s[i] | 32) != 'p' : (s[i] | 32) != 'e'); i++)
            nz |= (s[i] >= '1' && s[i] <= '9') ||
                  (hex && (s[i] | 32) >= 'a' && (s[i] | 32) <= 'f');
        if (!nz)
            return;
    }
    if (kd == cc::AstTypeFloat16) {
        if (big) {
            lim = "6.5504E+4";
        } else {
            lim = "5.96046E-8";
        }
    } else if (kd == cc::AstTypeFloat) {
        if (big) {
            lim = "3.40282347E+38";
        } else {
            lim = "1.40129846E-45";
        }
    } else if (q) {
        if (big) {
            lim = "1.18973149535723176508575932662800702E+4932";
        } else {
            lim = "6.47517511943802511092443895822764655E-4966";
        }
    } else {
        if (big) {
            lim = "1.7976931348623157E+308";
        } else {
            lim = "4.9406564584124654E-324";
        }
    }
    d = cc::report_warning_begin(
        c, "literal-range", true, nullptr, t->loc,
        "magnitude of floating-point constant too %s for type '%s'; %s is %s",
        big ? "large" : "small", cc::tyname(c, ty), big ? "maximum" : "minimum",
        lim);
    if (!d)
        return;
    pp::diag_record_label_add(c->p, d, t->loc, pp::token_end_find(c->p, t->loc),
                              nullptr);
    if (kd == cc::AstTypeLongDouble &&
        !q) { /* a constant binary128 holds: written for Arm Linux */
        U128 v = common::softfloat_parse(s, k);
        unsigned ex = static_cast<unsigned>(v >> 112) & 0x7fff;

        if (ex != 0x7fff && v << 1)
            pp::diag_record_help_set(
                c->p, d,
                "'long double' is 'double' on Apple; on Arm "
                "Linux it has 128 bits, %s",
                big ? "up to 1.19E+4932" : "down to 6.48E-4966");
    }
    pp::diag_record_emit(c->p, d);
}

static uint32_t literal_number_parse_text(cc::Context *c, const pp::Ptok *t,
                                          const char *s, size_t n)
{
    size_t i = 0;
    unsigned base = 10;
    U128 v = 0;
    bool over = false, over128 = false, u = false, isf = false, wb = false;
    int l = 0;
    std::array<char, 256> buf;

    /* floating? */
    if (n > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        for (size_t k = 2; k < n; k++)
            if (s[k] == '.' || s[k] == 'p' || s[k] == 'P')
                isf = true;
    } else {
        for (auto entry : common::vspan(s, n))
            if (entry == '.' || entry == 'e' || entry == 'E')
                isf = true;
    }
    if (isf) {
        size_t k = n;
        cc::AstQualifiedType ty = cc::type_basic(cc::AstTypeDouble);
        double d = 0.0;

        if (k >= 3 && (s[k - 3] | 32) == 'f' && s[k - 2] == '1' &&
            s[k - 1] == '6') {
            uint16_t h =
                common::softfloat_to_half(common::softfloat_parse(s, k - 3));

            ty = cc::type_basic(cc::AstTypeFloat16);
            if ((h & 0x7fff) == 0x7c00 || !(h & 0x7fff))
                cc::literal_range_warn(c, t, s, k - 3, ty,
                                       (h & 0x7fff) == 0x7c00);
            return cc::node_float_new(c, common::h_to_d(h), ty, t->loc);
        }
        while (k > 0 &&
               (s[k - 1] == 'f' || s[k - 1] == 'F' || s[k - 1] == 'l' ||
                s[k - 1] == 'L' || s[k - 1] == 'q' || s[k - 1] == 'Q'))
            k--;
        if (k < n && (s[k] == 'f' || s[k] == 'F'))
            ty = cc::type_basic(cc::AstTypeFloat);
        else if (
            k < n &&
            (s[k] == 'q' ||
             s[k] ==
                 'Q')) /* __float128 (x86-64; binary128 long double elsewhere) */
            ty = cc::type_basic(CC_X86_64(c) ? cc::AstTypeFloat128
                                             : cc::AstTypeLongDouble);
        else if (k < n)
            ty = cc::type_basic(cc::AstTypeLongDouble);
        if (k >= sizeof(buf))
            k = sizeof(buf) - 1;
        if (cc::type_is_float128(c, ty)) {
            U128 q = common::softfloat_parse_with_precision(
                s, k, cc::float_precision_bits(c, ty));
            unsigned ex = static_cast<unsigned>(q >> 112) & 0x7fff;

            if (ex == 0x7fff || !(q << 1)) [[unlikely]]
                cc::literal_range_warn(c, t, s, k, ty, ex == 0x7fff);
            return cc::node_float128_new(c, q, ty, t->loc);
        }
        memcpy(buf.data(), s, k);
        buf[k] = 0;
        d = AST_TYPE_KIND(c, ty) == cc::AstTypeFloat
                ? static_cast<double>(strtof(buf.data(), nullptr))
                : strtod(buf.data(), nullptr); /* one rounding */
        if (isinf(d) || d == 0) [[unlikely]]
            cc::literal_range_warn(c, t, s, k, ty, isinf(d));
        return cc::node_float_new(c, d, ty, t->loc);
    }
    if (n > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        base = 16, i = 2;
    else if (n > 1 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        base = 2, i = 2;
        if (c->o->std != 23)
            CC_REPORT_EXTENSION(c, "c23-extensions", cc::warning_group_pedantic,
                                t->loc,
                                "binary integer literals are a C23 extension");
    } else if (s[0] == '0')
        base = 8;
    for (; i < n; i++) {
        unsigned d = 0;
        char ch = s[i];

        if (ch == '\'')
            continue;
        if (ch >= '0' && ch <= '9')
            d = static_cast<unsigned>(ch - '0');
        else if (base == 16 && ch >= 'a' && ch <= 'f')
            d = static_cast<unsigned>(ch - 'a' + 10);
        else if (base == 16 && ch >= 'A' && ch <= 'F')
            d = static_cast<unsigned>(ch - 'A' + 10);
        else
            break;
        if (d >= base) {
            const char *selected = nullptr;
            if (base == 8) {
                selected = "octal";
            } else {
                selected = "binary";
            }
            cc::report_error(c, t->loc, "invalid digit '%c' in %s constant", ch,
                             selected);
            break;
        }
        if (v > (UINT64_MAX - d) / base)
            over = true;
        if (v > (~static_cast<U128>(0) - d) / base)
            over128 = true;
        v = v * base + d;
    }
    size_t suffix = i;
    for (; i < n; i++) {
        char ch = s[i];

        if ((ch == 'w' && i + 1 < n && s[i + 1] == 'b') ||
            (ch == 'W' && i + 1 < n && s[i + 1] == 'B')) {
            if (wb || l)
                cc::report_error(
                    c, t->loc,
                    "invalid suffix on bit-precise integer constant");
            wb = true;
            i++;
        } else if (ch == 'u' || ch == 'U')
            u = true;
        else if (ch == 'l' || ch == 'L')
            l++;
        else {
            cc::report_error(c, t->loc,
                             "invalid suffix '%.*s' on integer constant",
                             static_cast<int>(n - i), s + i);
            break;
        }
    }
    if (wb) {
        size_t selected_2 = 0;
        if (u) {
            selected_2 = 3u;
        } else {
            selected_2 = 2u;
        }
        if (n - suffix != selected_2)
            cc::report_error(c, t->loc,
                             "invalid suffix on bit-precise integer constant");
        unsigned bits = 0;
        if (v >> 64) {
            bits = static_cast<unsigned>(
                64 + std::bit_width(static_cast<uint64_t>(v >> 64)));
        } else if (v) {
            bits =
                static_cast<unsigned>(std::bit_width(static_cast<uint64_t>(v)));
        } else {
            bits = 1;
        }

        bits += !u;
        if (bits > 128 || over128)
            return cc::bitint_literal_parse(c, s, suffix, base, u, t->loc);
        return cc::node_integer_new(c, static_cast<I128>(v),
                                    cc::type_bitint(c, bits, u), t->loc);
    }
    if (over)
        cc::report_error(
            c, t->loc,
            "integer literal is too large to be represented in any "
            "integer type");
    {
        uint64_t magnitude = 0;
        if (v > UINT64_MAX) {
            magnitude = UINT64_MAX;
        } else {
            magnitude = static_cast<uint64_t>(v);
        }
        uint32_t r = cc::node_integer_new(
            c, static_cast<I128>(v),
            cc::literal_integer_type(c, magnitude, l, u, base == 10), t->loc);

        AST_NODE(r)->aux =
            base != 10
                ? cc::AstNumberRadix
                : 0; /* spelled with a leading 0 (-Wconstant-conversion) */
        return r;
    }
}

/* the common case: a clean decimal or hex integer with an optional u/l suffix */
CC_PRIVATE uint32_t literal_number_parse(cc::Context *c, const pp::Ptok *t)
{
    const unsigned char *s = reinterpret_cast<const unsigned char *>(t->s),
                        *e = s + t->len;
    uint64_t v = 0;
    bool dec = true, u = false;
    int l = 0;

    if (t->flags & lex::LexTokenFlagSpliced) [[unlikely]]
        return cc::literal_number_parse_slow(c, t);
    if (s[0] == '0' && e - s > 1) {
        if ((s[1] | 32) != 'x' || e - s > 18)
            return cc::literal_number_parse_slow(
                c, t); /* octal, binary, 0.5, long hex */
        dec = false;
        s += 2;
        if (s == e)
            return cc::literal_number_parse_slow(c, t);
        for (; s < e; s++) {
            unsigned d = *s - '0', h = (*s | 32) - 'a';

            if (d < 10)
                v = v << 4 | d;
            else if (h < 6)
                v = v << 4 | (h + 10);
            else
                break;
        }
    } else {
        if (e - s > 19)
            return cc::literal_number_parse_slow(c, t);
        for (; s < e; s++) {
            unsigned d = *s - '0';

            if (d >= 10)
                break;
            v = v * 10 + d;
        }
    }
    for (; s < e; s++) {
        if ((*s | 32) == 'u' && !u)
            u = true;
        else if ((*s | 32) == 'l' && l < 2)
            l++;
        else
            return cc::literal_number_parse_slow(
                c, t); /* float, separators, odd suffixes */
    }
    {
        cc::AstQualifiedType ty = 0;
        if (!l && !u && v <= INT32_MAX) {
            ty = cc::type_basic(cc::AstTypeInt);
        } else {
            ty = cc::literal_integer_type(c, v, l, u, dec);
        }
        uint32_t r = cc::node_new(c, cc::AstNodeNumber, ty, t->loc);
        AST_NODE(r)->a = c->nipool;
        c->ipool[c->nipool++] = v;

        AST_NODE(r)->aux =
            dec ? 0
                : cc::AstNumberRadix; /* spelled with a leading 0 (-Wconstant-conversion) */
        return r;
    }
}

/* one (possibly multi-byte UTF-8) escape or character of a literal */
static uint32_t literal_character_parse(cc::Context *c, const char **ps,
                                        const char *e, const pp::Ptok *t,
                                        int kind, bool *wide_ok)
{
    const auto *s = reinterpret_cast<const unsigned char *>(*ps);
    uint32_t v = 0;

    *wide_ok = true;
    if (*s != '\\') {
        if (*s < 0x80) {
            *ps = reinterpret_cast<const char *>(s) + 1;
            return *s;
        }
        /* UTF-8: decode (narrow literals store the bytes as they are) */
        *wide_ok = false;
        *ps = reinterpret_cast<const char *>(s) + 1;
        return *s;
    }
    s++;
    switch (*s) {
    case 'n':
        v = '\n';
        s++;
        break;
    case 't':
        v = '\t';
        s++;
        break;
    case 'r':
        v = '\r';
        s++;
        break;
    case 'a':
        v = 7;
        s++;
        break;
    case 'b':
        v = 8;
        s++;
        break;
    case 'f':
        v = 12;
        s++;
        break;
    case 'v':
        v = 11;
        s++;
        break;
    case 'e':
    case 'E':
        v = 27;
        s++;
        break;
    case '\\':
    case '\'':
    case '"':
    case '?':
        v = *s++;
        break;
    case 'x': {
        uint32_t limit = 0;
        if (kind == lex::LexTokenUtf16Character ||
            kind == lex::LexTokenUtf16String) {
            limit = 0xffffu;
        } else if ((kind == lex::LexTokenWideCharacter ||
                    kind == lex::LexTokenWideString)) {
            if (c->o->short_wchar) {
                limit = 0xffffu;
            } else {
                limit = UINT32_MAX;
            }
        } else if ((kind == lex::LexTokenUtf32Character ||
                    kind == lex::LexTokenUtf32String)) {
            limit = UINT32_MAX;
        } else {
            limit = 0xffu;
        }
        bool overflow = false;

        s++;
        v = 0;
        while (reinterpret_cast<const char *>(s) < e &&
               ((*s >= '0' && *s <= '9') ||
                ((*s | 32) >= 'a' && (*s | 32) <= 'f'))) {
            uint32_t selected = 0;
            if (*s <= '9') {
                selected = static_cast<uint32_t>(*s - '0');
            } else {
                selected = static_cast<uint32_t>((*s | 32) - 'a' + 10);
            }
            auto digit = selected;

            overflow |= v > (limit - digit) / 16;
            v = v * 16 + digit;
            s++;
        }
        if (overflow) {
            uint32_t loc = t->loc;

            if (!(t->flags & (static_cast<unsigned>(lex::LexTokenFlagSpliced) |
                              static_cast<unsigned>(pp::PpTokenFlagFromMacro))))
                loc += static_cast<uint32_t>(*ps - (e + 1 - t->len)) +
                       (t->kind == lex::LexTokenUtf8Character && t->s[0] == '\''
                            ? 2
                            : 0);
            cc::report_error(c, loc, "hex escape sequence out of range");
        }
        break;
    }
    case 'u':
    case 'U': {
        int nd = 0;
        if (*s == 'u') {
            nd = 4;
        } else {
            nd = 8;
        }

        s++;
        v = 0;
        for (int k = 0; k < nd && reinterpret_cast<const char *>(s) < e;
             k++, s++)
            v = v * 16 + static_cast<uint32_t>(
                             *s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
        *wide_ok = false; /* caller encodes */
        *ps = reinterpret_cast<const char *>(s);
        return v | 0x80000000u; /* marks a code point */
    }
    default:
        if (*s >= '0' && *s <= '7') {
            v = 0;
            for (int k = 0; k < 3 && *s >= '0' && *s <= '7'; k++, s++)
                v = v * 8 + static_cast<uint32_t>(*s - '0');
        } else {
            uint32_t loc = t->loc;

            /* Spliced or expanded spelling has no direct byte offset in the source. */
            if (!(t->flags & (static_cast<unsigned>(lex::LexTokenFlagSpliced) |
                              static_cast<unsigned>(pp::PpTokenFlagFromMacro))))
                loc += static_cast<uint32_t>(*ps - t->s);
            cc::report_warning(c, "unknown-escape-sequence", true, nullptr, loc,
                               nullptr, 0, nullptr, 0,
                               "unknown escape sequence '\\%c'", *s);
            v = *s++;
        }
    }
    *ps = reinterpret_cast<const char *>(s);
    return v;
}

static int literal_element_size(int kind, int target)
{
    switch (kind) {
    case lex::LexTokenWideString:
    case lex::LexTokenWideCharacter: {
        if (target) {
            return 2;
        }
        return 4;
    }
    case lex::LexTokenUtf16String:
    case lex::LexTokenUtf16Character:
        return 2;
    case lex::LexTokenUtf32String:
    case lex::LexTokenUtf32Character:
        return 4;
    default:
        (void)target;
        return 1;
    }
}

static size_t literal_utf8_encode(uint32_t cp, char *o)
{
    if (cp < 0x80) {
        o[0] = static_cast<char>(cp);
        return 1;
    }
    if (cp < 0x800) {
        o[0] = static_cast<char>(0xC0 | cp >> 6);
        o[1] = static_cast<char>(0x80 | (cp & 63));
        return 2;
    }
    if (cp < 0x10000) {
        o[0] = static_cast<char>(0xE0 | cp >> 12);
        o[1] = static_cast<char>(0x80 | ((cp >> 6) & 63));
        o[2] = static_cast<char>(0x80 | (cp & 63));
        return 3;
    }
    o[0] = static_cast<char>(0xF0 | cp >> 18);
    o[1] = static_cast<char>(0x80 | ((cp >> 12) & 63));
    o[2] = static_cast<char>(0x80 | ((cp >> 6) & 63));
    o[3] = static_cast<char>(0x80 | (cp & 63));
    return 4;
}

CC_PRIVATE bool token_kind_is_string(int k)
{
    return k >= lex::LexTokenString && k <= lex::LexTokenUtf32String;
}

/* adjacent string literals -> one AST_NODE_STRING of type char[AST_NODE] (or wide) */
CC_PRIVATE uint32_t literal_string_parse(cc::Context *c)
{
    uint32_t loc = cc::tok(c)->loc;
    int kind = lex::LexTokenString;
    size_t count = 0, cap = 8;
    pp::Ptok local[8], *tokens = local;

    /* The final prefix applies to every token, even a narrow escape before
	 * the prefixed token. Save the complete run before decoding; pp's
	 * temporary spellings must survive advancing beyond its token window. */
    pp::temporary_hold(c->p, 1);
    while (cc::token_kind_is_string(cc::tok(c)->kind)) {
        pp::Ptok *t = cc::tok(c);
        if (count == cap) {
            cap *= 2;
            auto *more =
                static_cast<pp::Ptok *>(malloc(cap * sizeof(pp::Ptok)));
            if (!more)
                cc::report_fatal(c, loc, "out of memory");
            memcpy(more, tokens, count * sizeof(*more));
            if (tokens != local)
                free(tokens);
            tokens = more;
        }
        tokens[count++] = *t;
        if (t->kind != lex::LexTokenString) {
            if (kind != lex::LexTokenString && kind != t->kind)
                cc::report_error(c, t->loc,
                                 "unsupported non-standard concatenation of "
                                 "string literals");
            else
                kind = t->kind;
        }
        cc::next(c);
    }
    uint32_t r = cc::literal_string_build(c, common::vspan(tokens, count), loc);

    pp::temporary_hold(c->p, 0);
    if (tokens != local)
        free(tokens);
    return r;
}

/* the string literal of these pieces, concatenated (the last prefix the kind of every piece): a
   STRING node, an lvalue of its array type; a raw piece (R"delim(...)delim") is taken as written */
CC_PRIVATE uint32_t literal_string_build(
    cc::Context *c, common::VspanRange<const pp::Ptok> tokens, uint32_t loc)
{
    int kind = lex::LexTokenString;
    size_t n = 0;

    for (const auto &token : tokens)
        if (token.kind != lex::LexTokenString)
            kind = token.kind;
    int esz = cc::literal_element_size(kind, c->o->short_wchar);
    char *buf = c->hp; /* decoding does not fetch tokens or allocate AST data */
    for (const auto &token : tokens) {
        const pp::Ptok *t = &token;
        char *tmp = nullptr;
        size_t sl = t->len;
        const char *s = t->s, *e = nullptr;

        if (t->flags & lex::LexTokenFlagSpliced) [[unlikely]]
            s = pp::token_spell(
                t, tmp = static_cast<char *>(malloc(t->len + 1)), &sl);
        e = s + sl - 1;
        /* each source byte gives at most 4 bytes */
        if (buf + n + sl * 4 + 16 > c->hend) [[unlikely]] {
            cc::report_fatal(
                c, t->loc, "translation unit too large (front-end heap full)");
        }
        /* decoded in place, allocated after: addressable under ASan */
        common::asan_unpoison(buf + n, sl * 4 + 16);

        while (*s != '"')
            s++;
        if (s > t->s && s[-1] == 'R') {
            /* a raw string: R"delim( chars )delim", no escapes; each byte as it is (narrow) or as
               UTF-8's code point (wide) */
            const char *open = static_cast<const char *>(
                memchr(s, '(', static_cast<size_t>(e - s)));
            size_t dl = 0;
            if (open) {
                dl = static_cast<size_t>(open - s - 1);
            } else {
                dl = 0;
            }
            const char *b = open ? open + 1 : e, *end = e - dl - 1;

            for (const char *p = b; p < end;) {
                uint32_t v = static_cast<unsigned char>(*p++);

                if (esz > 1 && v >= 0x80) {
                    int more = 0;
                    if (v >= 0xF0) {
                        more = 3;
                    } else if (v >= 0xE0) {
                        more = 2;
                    } else if (v >= 0xC0) {
                        more = 1;
                    } else {
                        more = 0;
                    }

                    if (more == 3) {
                        v &= 7;
                    } else if (more == 2) {
                        v &= 15;
                    } else if (more == 1) {
                        v &= 31;
                    } else {
                        v &= 0xff;
                    }
                    for (int k = 0; k < more && p < end; k++, p++)
                        v = v << 6 | (static_cast<unsigned char>(*p) & 63);
                }
                if (esz == 1)
                    buf[n++] = static_cast<char>(v);
                else if (esz == 2 && v >= 0x10000) {
                    auto hi = static_cast<uint16_t>(0xD800 +
                                                    ((v - 0x10000) >> 10)),
                         lo = static_cast<uint16_t>(0xDC00 +
                                                    ((v - 0x10000) & 0x3ff));

                    memcpy(buf + n, &hi, 2), n += 2;
                    memcpy(buf + n, &lo, 2), n += 2;
                } else if (esz == 2) {
                    auto w = static_cast<uint16_t>(v);

                    memcpy(buf + n, &w, 2), n += 2;
                } else
                    memcpy(buf + n, &v, 4), n += 4;
            }
            free(tmp);
            continue;
        }
        s++;
        while (s < e) {
            bool ok = false;
            uint32_t v = 0;

            if (esz == 1) {
                const char *q = static_cast<const char *>(
                    memchr(s, '\\', static_cast<size_t>(e - s)));

                if (!q)
                    q = e;
                memcpy(buf + n, s, static_cast<size_t>(q - s));
                n += static_cast<size_t>(q - s);
                s = q;
                if (s == e)
                    break;
            }
            v = cc::literal_character_parse(c, &s, e, t, kind, &ok);
            if (esz == 1) {
                if (!ok && (v & 0x80000000u))
                    n += cc::literal_utf8_encode(v & 0x7fffffffu, buf + n);
                else
                    buf[n++] = static_cast<char>(v);
            } else {
                if (!ok && !(v & 0x80000000u)) {
                    /* UTF-8 sequence in a wide literal: decode */
                    const unsigned char *u =
                        reinterpret_cast<const unsigned char *>(s) - 1;
                    uint32_t cp = *u;
                    int more = 0;
                    if (cp >= 0xF0) {
                        more = 3;
                    } else if (cp >= 0xE0) {
                        more = 2;
                    } else if (cp >= 0xC0) {
                        more = 1;
                    } else {
                        more = 0;
                    }

                    if (more == 3) {
                        cp &= 7;
                    } else if (more == 2) {
                        cp &= 15;
                    } else if (more == 1) {
                        cp &= 31;
                    } else {
                        cp &= 0xff;
                    }
                    for (int k = 0; k < more && s < e; k++, s++)
                        cp = cp << 6 | (static_cast<unsigned char>(*s) & 63);
                    v = cp;
                }
                if (!ok)
                    v &= 0x7fffffffu;
                if (esz == 2 && v >= 0x10000) {
                    auto hi = static_cast<uint16_t>(0xD800 +
                                                    ((v - 0x10000) >> 10)),
                         lo = static_cast<uint16_t>(0xDC00 +
                                                    ((v - 0x10000) & 0x3ff));

                    memcpy(buf + n, &hi, 2), n += 2;
                    memcpy(buf + n, &lo, 2), n += 2;
                } else if (esz == 2) {
                    auto w = static_cast<uint16_t>(v);

                    memcpy(buf + n, &w, 2), n += 2;
                } else {
                    memcpy(buf + n, &v, 4), n += 4;
                }
            }
        }
        free(tmp);
    }
    memset(buf + n, 0, static_cast<size_t>(esz));
    n += static_cast<size_t>(esz);
    {
        char *keep = static_cast<char *>(cc::heap_allocate(c, n));
        uint32_t si = c->nstr++;
        cc::AstQualifiedType et = 0;

        c->strs[si] = VCC_LITERAL(Cstr, keep, (uint32_t)(n / (size_t)esz),
                                  (uint8_t)esz, (uint8_t)kind);
        if (esz == 1) {
            et = cc::type_basic(kind == lex::LexTokenUtf8String &&
                                        cc::keyword_map == cc::keyword_map_c23
                                    ? cc::AstTypeUnsignedChar
                                    : cc::AstTypeChar);
        } else if (kind == lex::LexTokenWideString) {
            et = c->t_wchar;
        } else if (kind == lex::LexTokenUtf16String) {
            et = c->t_char16;
        } else {
            et = c->t_char32;
        }
        {
            uint32_t r = cc::node_new(
                c, cc::AstNodeString,
                cc::type_array(c, et, n / static_cast<size_t>(esz), 0), loc);

            c->nodes[r].a = si;
            c->nodes[r].flags = cc::AstNodeFlagLvalue;
            return r;
        }
    }
}

/* a character literal's value and type (*ty), from its token (C's, C++'s) */
CC_PRIVATE I128 literal_character_value(cc::Context *c, const pp::Ptok *t,
                                        cc::AstQualifiedType *out_ty)
{
    char *tmp = VALLOCA(char, t->len + 1);
    size_t sl = 0;
    const char *s = pp::token_spell(t, tmp, &sl), *e = s + sl - 1;
    int kind = t->kind;
    I128 v = 0;
    int nch = 0;
    cc::AstQualifiedType ty = cc::type_basic(cc::AstTypeInt);

    while (*s != '\'')
        s++;
    s++;
    while (s < e) {
        bool ok = false;
        uint32_t x = cc::literal_character_parse(c, &s, e, t, kind, &ok);

        if (kind == lex::LexTokenCharacter) {
            if (!ok && (x & 0x80000000u)) {
                std::array<char, 4> u;
                size_t k = cc::literal_utf8_encode(x & 0x7fffffffu, u.data());

                for (auto entry : common::vspan(u.data(), k))
                    v = (v << 8) | static_cast<unsigned char>(entry), nch++;
                continue;
            }
            v = (v << 8) | (x & 0xff);
            nch++;
        } else {
            if (!ok && !(x & 0x80000000u)) {
                const unsigned char *u =
                    reinterpret_cast<const unsigned char *>(s) - 1;
                uint32_t cp = *u;
                int more = 0;
                if (cp >= 0xF0) {
                    more = 3;
                } else if (cp >= 0xE0) {
                    more = 2;
                } else if (cp >= 0xC0) {
                    more = 1;
                } else {
                    more = 0;
                }

                if (more == 3) {
                    cp &= 7;
                } else if (more == 2) {
                    cp &= 15;
                } else if (more == 1) {
                    cp &= 31;
                } else {
                    cp &= 0xff;
                }
                for (int k = 0; k < more && s < e; k++, s++)
                    cp = cp << 6 | (static_cast<unsigned char>(*s) & 63);
                x = cp;
            }
            if (ok) {
                v = static_cast<I128>(x);
            } else {
                v = static_cast<I128>(x & 0x7fffffffu);
            }
            nch++;
        }
    }
    if (nch > 1) [[unlikely]] {
        if (kind == lex::LexTokenCharacter) {
            /* clang: 4 characters are -Wfour-char-constants (off); more is too long as well */
            if (nch != 4)
                cc::report_warning(c, "multichar", true, nullptr, t->loc,
                                   nullptr, 0, nullptr, 0,
                                   "multi-character character constant");
            if (nch > 4)
                cc::report(c, "warning", t->loc, nullptr, 0, nullptr, 0,
                           "character constant too long for its type");
        } else if (kind == lex::LexTokenWideCharacter) {
            cc::report_error(
                c, t->loc,
                "wide character literals may not contain multiple characters");
        } else {
            cc::report_error(c, t->loc,
                             "Unicode character literals may not contain "
                             "multiple characters");
        }
    }
    if (kind == lex::LexTokenCharacter) {
        if (nch == 1) {
            if (c->o->unsigned_char) {
                v = static_cast<I128>(static_cast<uint8_t>(v));
            } else {
                v = static_cast<int8_t>(v);
            }
        } else
            v = static_cast<int32_t>(static_cast<uint32_t>(v));
    } else if (kind == lex::LexTokenWideCharacter) {
        ty = c->t_wchar;
        if (c->o->short_wchar)
            v = static_cast<uint16_t>(v);
    } else if (kind == lex::LexTokenUtf16Character) {
        ty = c->t_char16;
        v = static_cast<uint16_t>(v);
    } else if (kind == lex::LexTokenUtf32Character) {
        ty = c->t_char32;
    } else if (kind == lex::LexTokenUtf8Character) {
        if (c->o->unsigned_char) {
            ty = cc::type_basic(cc::AstTypeUnsignedChar);
        } else {
            ty = cc::type_basic(cc::AstTypeChar);
        }
        ty = cc::type_basic(cc::AstTypeUnsignedChar);
    }
    *out_ty = ty;
    return v;
}

CC_PRIVATE uint32_t literal_character_build(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    cc::AstQualifiedType ty = 0;
    I128 v = cc::literal_character_value(c, t, &ty);
    uint32_t loc = t->loc; /* (t is the next token after next()) */

    cc::next(c);
    return cc::node_integer_new(c, v, ty, loc);
}

} // namespace cc
