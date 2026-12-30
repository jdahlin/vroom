/* vcc front end: literals: numbers, characters, strings */
module;

#include <math.h>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"
#include "common/softfloat.h"
#include "common/utf8.h"
#include "frontend/lex/keywords.h"
#include "frontend/lex/literal.h"
#include "port/stack-guard.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- literals ---------------- */

/* the type of an integer literal (C11 6.4.4.1p5) */
static inline cc::AstQualifiedType
literal_integer_type(cc::Context *c, uint64_t v, int l, bool u, bool dec)
{
    /* long: 64 bits, or 32 under LLP64 */
    uint64_t lmax = cc::long_is_4_bytes(c) ? INT32_MAX : INT64_MAX,
             ulmax = cc::long_is_4_bytes(c) ? UINT32_MAX : UINT64_MAX;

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
    return cc::type_basic(cc::AstTypeUnsignedLongLong);
}

static lex::LiteralDialect literal_dialect(const cc::Context *c)
{
    return {.microsoft_suffixes = c->o->ms_extensions != 0,
            .universal_names_of_basic_characters = c->o->std == 23};
}

/* what lex::read_number and lex::read_character found in the literal t */
static VNOINLINE VCOLD void
literal_findings_report(cc::Context *c, const pp::Ptok *t,
                        const lex::LiteralFindings &findings)
{
    using lex::LiteralProblem;

    for (const lex::LiteralFinding &finding : findings) {
        /* a spliced or expanded spelling has no direct offset in the source */
        uint32_t loc = t->loc;
        if (finding.at &&
            !(t->flags & (static_cast<unsigned>(lex::LexTokenFlagSpliced) |
                          static_cast<unsigned>(pp::PpTokenFlagFromMacro)))) {
            loc += finding.at;
            /* (the lexer leaves u8 out of the spelling) */
            if (t->kind == lex::LexTokenUtf8Character && t->s[0] == '\'')
                loc += 2;
        }
        const std::string_view text = finding.text();
        const int n = static_cast<int>(text.size());
        const char *s = text.data();
        const bool other = finding.choice != 0;

        switch (finding.problem) {
        case LiteralProblem::SeparatorNotBetweenDigits:
            if (other)
                cc::report_error(
                    c, loc,
                    "digit separator cannot appear at end of digit sequence");
            else
                cc::report_error(
                    c, loc,
                    "digit separator cannot appear at start of digit sequence");
            break;
        case LiteralProblem::InvalidDigit: {
            static constexpr auto bases =
                std::to_array<const char *>({"decimal", "octal", "binary"});
            cc::report_error(c, loc, "invalid digit '%c' in %s constant", *s,
                             bases[finding.choice]);
            break;
        }
        case LiteralProblem::ExponentHasNoDigits:
            cc::report_error(c, loc, "exponent has no digits");
            break;
        case LiteralProblem::HexadecimalRequires:
            if (other)
                cc::report_error(
                    c, loc,
                    "hexadecimal floating constant requires a significand");
            else
                cc::report_error(
                    c, loc,
                    "hexadecimal floating constant requires an exponent");
            break;
        case LiteralProblem::HexadecimalFloating:
            break;
        case LiteralProblem::BinaryLiteral:
            if (c->o->std != 23)
                cc::report_extension(
                    c, "c23-extensions", cc::warning_group_pedantic, loc,
                    "binary integer literals are a C23 extension");
            break;
        case LiteralProblem::OctalPrefix:
            cc::report_extension(c, "c2y-extensions",
                                 cc::warning_group_pedantic, loc,
                                 "octal integer literals are a C2y extension");
            break;
        case LiteralProblem::InvalidSuffix:
            if (other)
                cc::report_error(
                    c, loc, "invalid suffix '%.*s' on floating constant", n, s);
            else
                cc::report_error(
                    c, loc, "invalid suffix '%.*s' on integer constant", n, s);
            break;
        case LiteralProblem::UniversalNameInvalid:
            cc::report_error(c, loc, "invalid universal character");
            break;
        case LiteralProblem::UniversalNameBasic:
            if (finding.error)
                cc::report_error(c, loc,
                                 "character '%c' cannot be specified by a "
                                 "universal character name",
                                 *s);
            break;
        case LiteralProblem::UniversalNameControl:
            if (finding.error)
                cc::report_error(
                    c, loc,
                    "universal character name refers to a control character");
            break;
        case LiteralProblem::UniversalNameIncomplete:
            cc::report_error(c, loc, "incomplete universal character name");
            break;
        case LiteralProblem::NoHexadecimalDigits:
            cc::report_error(c, loc, "\\%c used with no following hex digits",
                             *s);
            break;
        case LiteralProblem::NonstandardEscape:
            cc::report_extension(c, "pedantic", cc::warning_group_pedantic, loc,
                                 "use of non-standard escape character '\\%c'",
                                 *s);
            break;
        case LiteralProblem::UnknownEscape:
            cc::report_warning(c, "unknown-escape-sequence", true, nullptr, loc,
                               nullptr, 0, nullptr, 0,
                               "unknown escape sequence '\\%c'", *s);
            break;
        case LiteralProblem::MissingBrace:
            cc::report_error(c, loc,
                             "expected '{' after '\\%c' escape sequence", *s);
            break;
        case LiteralProblem::UnclosedEscape:
            cc::report_error(c, loc, "expected '}'");
            break;
        case LiteralProblem::EmptyEscape:
            cc::report_error(c, loc,
                             "delimited escape sequence cannot be empty");
            break;
        case LiteralProblem::InvalidEscapeDigit:
            cc::report_error(c, loc, "invalid digit '%c' in escape sequence",
                             *s);
            break;
        case LiteralProblem::DelimitedEscape:
            cc::report_extension(c, "delimited-escape-sequence-extension",
                                 cc::warning_group_pedantic, loc,
                                 "%s escape sequences are a %s extension",
                                 other ? "named" : "delimited",
                                 other ? "Clang" : "C2y");
            break;
        case LiteralProblem::UnknownName:
            cc::report_error(
                c, loc, "'%.*s' is not a valid Unicode character name", n, s);
            break;
        case LiteralProblem::EscapeTooLarge:
            if (other)
                cc::report_error(c, loc, "octal escape sequence out of range");
            else
                cc::report_error(c, loc, "hex escape sequence out of range");
            break;
        }
    }
}

static uint32_t literal_floating_build(cc::Context *c, const pp::Ptok *t,
                                       const lex::NumberSpelling &number);
static uint32_t literal_integer_build(cc::Context *c, const pp::Ptok *t,
                                      const lex::NumberSpelling &number);

/* a constant that is not a plain integer; the GNU suffix i (or j) makes it
   imaginary: 0 + v i */
static VNOINLINE uint32_t literal_number_parse_slow(cc::Context *c,
                                                    const pp::Ptok *t)
{
    char *tmp = VALLOCA(char, t->len + 1);
    size_t n = 0;
    const char *s = pp::token_spell(t, tmp, &n);

    if (s != tmp)
        memcpy(tmp, s, n);
    tmp[n] = 0;
    lex::NumberSpelling number;
    lex::LiteralFindings findings;
    bool read = lex::read_number(tmp, n, literal_dialect(c), number, findings);
    if (findings.count)
        cc::literal_findings_report(c, t, findings);
    if (!read)
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                    t->loc);
    uint32_t v = 0;
    if (number.floating)
        v = cc::literal_floating_build(c, t, number);
    else
        v = cc::literal_integer_build(c, t, number);
    if (!number.imaginary)
        return v;
    cc::report_extension(c, "c2y-extensions", cc::warning_group_pedantic,
                         t->loc, "imaginary constants are a C2y extension");
    return cc::complex_node_new(
        c, cc::type_complex(c, cc::node_at(c, v)->ty),
        cc::lowering_zero(c, cc::node_at(c, v)->ty, t->loc), v, t->loc);
}

/* -Wliteral-range: a constant that rounds to infinity, or to zero although a digit is not 0 */
static VNOINLINE VCOLD void
literal_range_warn(cc::Context *c, const pp::Ptok *t, const char *s, size_t k,
                   cc::AstQualifiedType ty, bool big)
{
    bool hex = k > 1 && s[0] == '0' && (s[1] | 32) == 'x';
    int kd = cc::type_kind(c, ty);
    bool q = cc::type_is_float128(c, ty);
    const char *lim = nullptr;
    diag::Record *d = nullptr;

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
    if (kd == cc::AstTypeFloat16)
        lim = big ? "65504" : "5.9605E-8";
    else if (kd == cc::AstTypeFloat)
        lim = big ? "3.40282347E+38" : "1.40129846E-45";
    else if (q && cc::float_precision_bits(c, ty) == VSOFTFLOAT_X87_80)
        lim = big ? "1.18973149535723176502E+4932"
                  : "3.64519953188247460253E-4951";
    else if (q)
        lim = big ? "1.18973149535723176508575932662800702E+4932"
                  : "6.47517511943802511092443895822764655E-4966";
    else
        lim = big ? "1.7976931348623157E+308" : "4.9406564584124654E-324";
    d = cc::report_warning_begin(
        c, "literal-range", true, nullptr, t->loc,
        "magnitude of floating-point constant too %s for type '%s'; %s is %s",
        big ? "large" : "small", cc::tyname(c, ty), big ? "maximum" : "minimum",
        lim);
    if (!d)
        return;
    diag::record_label_add(pp::diagnostics(c->p), d, t->loc,
                           pp::token_end_find(c->p, t->loc), nullptr);
    if (kd == cc::AstTypeLongDouble &&
        !q) { /* a constant binary128 holds: written for Arm Linux */
        U128 v = common::softfloat_parse(s, k);
        unsigned ex = static_cast<unsigned>(v >> 112) & 0x7fff;

        if (ex != 0x7fff && v << 1)
            diag::record_help_set(pp::diagnostics(c->p), d,
                                  "'long double' is 'double' on Apple; on Arm "
                                  "Linux it has 128 bits, %s",
                                  big ? "up to 1.19E+4932"
                                      : "down to 6.48E-4966");
    }
    diag::record_emit(pp::diagnostics(c->p), d);
}

static uint32_t literal_floating_build(cc::Context *c, const pp::Ptok *t,
                                       const lex::NumberSpelling &number)
{
    /* without the separators and the suffix */
    char *s = VALLOCA(char, number.suffix_begin + 1);
    size_t k = 0;
    for (size_t i = 0; i < number.suffix_begin; i++)
        if (number.spelling[i] != '\'')
            s[k++] = number.spelling[i];
    s[k] = 0;

    if (number.float16_suffix) {
        uint16_t h = common::softfloat_to_half(common::softfloat_parse(s, k));
        cc::AstQualifiedType ty = cc::type_basic(cc::AstTypeFloat16);

        if ((h & 0x7fff) == 0x7c00 || !(h & 0x7fff))
            cc::literal_range_warn(c, t, s, k, ty, (h & 0x7fff) == 0x7c00);
        return cc::node_float_new(c, common::h_to_d(h), ty, t->loc);
    }
    int kind = cc::AstTypeDouble;
    if (number.float_suffix)
        kind = cc::AstTypeFloat;
    else if (number.quad_suffix && cc::target_is_x86_64(c))
        kind = cc::AstTypeFloat128; /* binary128 long double elsewhere */
    else if (number.quad_suffix || number.long_suffix)
        kind = cc::AstTypeLongDouble;
    cc::AstQualifiedType ty = cc::type_basic(kind);
    if (cc::type_is_float128(c, ty)) {
        U128 q = common::softfloat_parse_with_precision(
            s, k, cc::float_precision_bits(c, ty));
        unsigned ex = static_cast<unsigned>(q >> 112) & 0x7fff;

        if (ex == 0x7fff || !(q << 1)) [[unlikely]]
            cc::literal_range_warn(c, t, s, k, ty, ex == 0x7fff);
        return cc::node_float128_new(c, q, ty, t->loc);
    }
    double d = 0.0; /* one rounding */
    if (kind == cc::AstTypeFloat)
        d = static_cast<double>(strtof(s, nullptr));
    else
        d = strtod(s, nullptr);
    if (isinf(d) || d == 0) [[unlikely]]
        cc::literal_range_warn(c, t, s, k, ty, isinf(d));
    return cc::node_float_new(c, d, ty, t->loc);
}

static uint32_t literal_integer_build(cc::Context *c, const pp::Ptok *t,
                                      const lex::NumberSpelling &number)
{
    bool beyond_128_bits = false, u = number.unsigned_suffix;
    U128 v = number.integer(&beyond_128_bits);
    auto low = static_cast<uint64_t>(v);

    if (number.size_suffix)
        cc::report_error(c, t->loc,
                         "'size_t' suffix for literals is a C++23 feature");
    if (number.bit_precise_suffix) {
        if (c->o->std != 23)
            cc::report_warning(c, "c23-extensions", true, nullptr, t->loc,
                               nullptr, 0, nullptr, 0,
                               "'_BitInt' suffix for literals is a C23 "
                               "extension");
        unsigned bits = 1;
        if (v >> 64)
            bits = static_cast<unsigned>(
                64 + std::bit_width(static_cast<uint64_t>(v >> 64)));
        else if (v)
            bits = static_cast<unsigned>(std::bit_width(low));
        bits += !u;
        if (bits > 128 || beyond_128_bits)
            return cc::bitint_literal_parse(c, number.spelling,
                                            number.suffix_begin, number.base, u,
                                            t->loc);
        return cc::node_integer_new(c, static_cast<I128>(v),
                                    cc::type_bitint(c, bits, u), t->loc);
    }
    int l = number.long_suffix;
    if (number.long_long_suffix)
        l = 2;
    if (beyond_128_bits || v >> 64) {
        cc::report_error(
            c, t->loc,
            "integer literal is too large to be represented in any "
            "integer type");
        low = UINT64_MAX;
    } else if (number.base == 10 && !u && low > INT64_MAX) {
        cc::report_warning(c, "implicitly-unsigned-literal", true, nullptr,
                           t->loc, nullptr, 0, nullptr, 0,
                           "integer literal is too large to be represented in "
                           "a signed integer type, interpreting as unsigned");
        u = true;
        l = 2;
    }
    uint32_t r = cc::node_integer_new(
        c, static_cast<I128>(v),
        cc::literal_integer_type(c, low, l, u, number.base == 10), t->loc);
    if (number.base != 10) /* (-Wconstant-conversion) */
        cc::node_at(c, r)->aux = cc::AstNumberRadix;
    return r;
}

/* the common case: a clean decimal or hex integer with an optional u/l suffix */
uint32_t literal_number_parse(cc::Context *c, const pp::Ptok *t)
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
        else if ((*s | 32) == 'l' && (!l || (l == 1 && s[-1] == *s)))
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
            if (dec && !u && v > INT64_MAX) [[unlikely]]
                return cc::literal_number_parse_slow(c, t);
            ty = cc::literal_integer_type(c, v, l, u, dec);
        }
        uint32_t r = cc::node_new(c, cc::AstNodeNumber, ty, t->loc);
        cc::node_at(c, r)->a = c->nipool;
        c->ipool[c->nipool++] = v;

        cc::node_at(c, r)->aux =
            dec ? 0
                : cc::AstNumberRadix; /* spelled with a leading 0 (-Wconstant-conversion) */
        return r;
    }
}

/* the character at s[*i] of the literal t, spelled s[0, n); its encoding's code
   units have `size` bytes */
static lex::LiteralCharacter literal_character_read(cc::Context *c,
                                                    const pp::Ptok *t,
                                                    const char *s, size_t n,
                                                    size_t *i, int size)
{
    uint32_t largest = UINT32_MAX;
    if (size < 4)
        largest = (1u << (8 * size)) - 1;
    lex::LiteralFindings findings;
    lex::LiteralCharacter character =
        lex::read_character(s, n, i, largest, literal_dialect(c), findings);
    if (findings.count)
        cc::literal_findings_report(c, t, findings);
    return character;
}

/* a character's code units of `size` bytes at `out`, and their bytes */
static size_t literal_character_encode(const lex::LiteralCharacter &character,
                                       int size, char *out)
{
    if (size == 1) {
        if (character.is_code_point)
            return common::utf8_encode(character.value,
                                       reinterpret_cast<unsigned char *>(out));
        *out = static_cast<char>(character.value);
        return 1;
    }
    if (size == 2) {
        std::array<uint16_t, 2> units;
        size_t n = 2 * common::utf16_encode(character.value, units.data());
        memcpy(out, units.data(), n);
        return n;
    }
    memcpy(out, &character.value, 4);
    return 4;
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

bool token_kind_is_string(int k)
{
    return k >= lex::LexTokenString && k <= lex::LexTokenUtf32String;
}

/* a character of a literal with a prefix that is not UTF-8 */
static void literal_encoding_report(cc::Context *c, const pp::Ptok *t)
{
    if (cc::token_kind_is_string(t->kind))
        cc::report_error(c, t->loc,
                         "illegal character encoding in string literal");
    else
        cc::report_error(c, t->loc,
                         "illegal character encoding in character literal");
}

/* adjacent string literals -> one AST_NODE_STRING of type char[AST_NODE] (or wide) */
uint32_t literal_string_parse(cc::Context *c)
{
    uint32_t loc = cc::tok(c)->loc;
    int kind = lex::LexTokenString;
    common::Owned<
        common::vector<pp::Ptok, common::InlineAllocator<8 * sizeof(pp::Ptok)>>>
        tokens;

    /* The final prefix applies to every token, even a narrow escape before
	 * the prefixed token. Save the complete run before decoding; pp's
	 * temporary spellings must survive advancing beyond its token window. */
    pp::temporary_hold(c->p, 1);
    while (cc::token_kind_is_string(cc::tok(c)->kind)) {
        pp::Ptok *t = cc::tok(c);
        tokens.push_back(*t);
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
    uint32_t r = cc::literal_string_build(
        c, common::vspan(tokens.data(), tokens.size()), loc);

    pp::temporary_hold(c->p, 0);
    return r;
}

/* the string literal of these pieces, concatenated (the last prefix the kind of every piece): a
   STRING node, an lvalue of its array type; a raw piece (R"delim(...)delim") is taken as written */
uint32_t literal_string_build(cc::Context *c,
                              common::VspanRange<const pp::Ptok> tokens,
                              uint32_t loc)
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
        const char *spelling = s; /* t->s, or its copy without the splices */
        /* each source byte gives at most 4 bytes */
        if (buf + n + sl * 4 + 16 > c->hend) [[unlikely]] {
            cc::report_fatal(
                c, t->loc, "translation unit too large (front-end heap full)");
        }
        /* decoded in place, allocated after: addressable under ASan */
        common::asan_unpoison(buf + n, sl * 4 + 16);

        while (*s != '"')
            s++;
        if (s > spelling && s[-1] == 'R') {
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

            if (esz == 1) {
                memcpy(buf + n, b, static_cast<size_t>(end - b));
                n += static_cast<size_t>(end - b);
                b = end;
            }
            while (b < end) {
                lex::LiteralCharacter character = {
                    .value = static_cast<unsigned char>(*b)};
                uint32_t length = common::utf8_decode(
                    reinterpret_cast<const unsigned char *>(b),
                    static_cast<uint32_t>(end - b), &character.value);
                if (!length) {
                    literal_encoding_report(c, t);
                    length = 1;
                }
                b += length;
                n += literal_character_encode(character, esz, buf + n);
            }
            free(tmp);
            continue;
        }
        s++;
        while (s < e) {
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
            auto at = static_cast<size_t>(s - spelling);
            lex::LiteralCharacter character = literal_character_read(
                c, t, spelling, static_cast<size_t>(e - spelling), &at, esz);
            s = spelling + at;
            if (character.invalid_encoding)
                literal_encoding_report(c, t);
            n += literal_character_encode(character, esz, buf + n);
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
I128 literal_character_value(cc::Context *c, const pp::Ptok *t,
                             cc::AstQualifiedType *out_ty)
{
    char *tmp = VALLOCA(char, t->len + 1);
    size_t sl = 0;
    const char *s = pp::token_spell(t, tmp, &sl), *e = s + sl - 1;
    int kind = t->kind;
    I128 v = 0;
    int nch = 0;
    bool wrong = false;
    cc::AstQualifiedType ty = cc::type_basic(cc::AstTypeInt);
    const int size = cc::literal_element_size(kind, c->o->short_wchar);
    /* the largest character: one code unit, of ASCII for UTF-8 */
    uint32_t largest = 0x7f;
    if (size == 2)
        largest = 0xffff;
    else if (size == 4)
        largest = 0x10ffff;
    auto end = static_cast<size_t>(e - s);
    size_t at = 0;

    while (s[at] != '\'')
        at++;
    at++;
    while (at < end) {
        lex::LiteralCharacter character =
            literal_character_read(c, t, s, end, &at, size);

        wrong |= character.error;
        if (character.invalid_encoding && kind != lex::LexTokenCharacter)
            literal_encoding_report(c, t);
        else if (character.is_code_point && !character.error &&
                 character.value > largest)
            cc::report_error(c, t->loc,
                             "character too large for enclosing character "
                             "literal type");
        if (kind == lex::LexTokenCharacter)
            v = (v << 8) | (character.value & 0xff);
        else
            v = static_cast<I128>(character.value);
        nch++;
    }
    if (nch > 1 && !wrong) [[unlikely]] {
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

uint32_t literal_character_build(cc::Context *c)
{
    pp::Ptok *t = cc::tok(c);
    cc::AstQualifiedType ty = 0;
    I128 v = cc::literal_character_value(c, t, &ty);
    uint32_t loc = t->loc; /* (t is the next token after next()) */

    cc::next(c);
    return cc::node_integer_new(c, v, ty, loc);
}

} // namespace cc

} // extern "C++"
