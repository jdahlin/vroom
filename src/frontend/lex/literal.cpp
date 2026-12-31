/*
 * literal.cpp: the spelling of number, character and string literals, for C
 * and C++ (literal.h).
 */
#include "frontend/lex/literal.h"
#include "common/format.h"
#include "common/utf8.h"
#include "frontend/lex/character-names.h"
#include <string.h>

namespace lex
{

void LiteralFindings::add(const LiteralFinding &finding)
{
    error |= finding.error;
    if (count < list.size())
        list[count++] = finding;
}

static bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static bool is_hexadecimal_digit(int c)
{
    return common::hex_digit_value(c) >= 0;
}

/*
 * [lex.ext]/1: "If a token matches both user-defined-literal and another
 * literal kind, it is treated as the latter."  So a suffix is first tried as
 * an integer-suffix or floating-point-suffix, and only then as a ud-suffix.
 * [over.literal]/1 reserves the ud-suffixes that do not begin with an
 * underscore for the standard library; as clang, only those the library uses
 * are taken, any other is an invalid suffix.
 */
bool is_user_defined_suffix(const LiteralDialect &dialect, const char *s,
                            size_t n)
{
    if (!dialect.user_defined_suffixes || !n)
        return false;
    if (s[0] == '_')
        return n < 2 || s[1] != '_';
    if (!dialect.library_suffixes)
        return false;
    static constexpr auto library_suffixes = std::to_array<const char *>(
        {"h", "min", "s", "ms", "us", "ns", "il", "i", "if"});
    for (const char *l : library_suffixes)
        if (strlen(l) == n && !memcmp(l, s, n))
            return true;
    /* C++20's chrono literals d and y */
    return dialect.chrono_suffixes && n == 1 && (s[0] == 'd' || s[0] == 'y');
}

/*
 * The parts of a pp-number by the grammars of [lex.icon] and [lex.fcon]:
 * prefix, digits, fractional part, exponent, suffix, left to right.  Returns
 * false after a diagnostic if the pp-number is neither literal
 * ([lex.pptoken]/1).
 */
bool read_number(const char *s, size_t n, const LiteralDialect &dialect,
                 NumberSpelling &a, LiteralFindings &findings)
{
    a = NumberSpelling{};
    a.spelling = s;
    a.length = n;
    size_t i = 0;

    /* "'''_opt digit": a digit separator follows a digit and is followed by
       one; reported where a sequence of digits starts or ends with one */
    auto check_separator = [&](size_t where, bool after_digits) {
        size_t q = where;
        if (after_digits) {
            if (where == 0)
                return;
            q = where - 1;
        } else if (where >= n)
            return;
        if (s[q] != '\'')
            return;
        findings.add({.problem = LiteralProblem::SeparatorNotBetweenDigits,
                      .choice = after_digits,
                      .at = static_cast<uint32_t>(q)});
    };
    auto skip_digits = [&](size_t j, unsigned base) {
        for (; j < n; j++) {
            char c = s[j];
            bool digit = false;
            if (base == 16)
                digit = is_hexadecimal_digit(c);
            else
                digit = is_digit(c) && static_cast<unsigned>(c - '0') < base;
            if (!digit && c != '\'')
                break;
        }
        return j;
    };
    auto contains_digits = [&](size_t from, size_t to) {
        for (size_t j = from; j < to; j++)
            if (s[j] != '\'')
                return true;
        return false;
    };
    auto invalid_digit = [&](size_t j, uint8_t form) {
        findings.add({.problem = LiteralProblem::InvalidDigit,
                      .choice = form,
                      .at = static_cast<uint32_t>(j),
                      .spelled = {s + j, 1}});
    };
    /*
     *     exponent-part:
     *         'e' sign_opt digit-sequence
     *         'E' sign_opt digit-sequence
     *
     *     binary-exponent-part:
     *         'p' sign_opt digit-sequence
     *         'P' sign_opt digit-sequence
     */
    auto exponent_part = [&](size_t j) {
        check_separator(j, true);
        size_t exponent = j++;
        a.exponent = true;
        if (j < n && (s[j] == '+' || s[j] == '-'))
            j++;
        size_t end = skip_digits(j, 10);
        if (!contains_digits(j, end)) {
            if (!findings.error)
                findings.add({.problem = LiteralProblem::ExponentHasNoDigits,
                              .at = static_cast<uint32_t>(exponent)});
            return j;
        }
        check_separator(j, false);
        return end;
    };
    /* what follows the digits of a decimal-literal or octal-literal: a
       fractional-constant's period and an exponent-part make it a
       decimal-floating-point-literal */
    auto decimal_or_octal_rest = [&](size_t j) {
        if (j < n && is_hexadecimal_digit(s[j]) && s[j] != 'e' && s[j] != 'E' &&
            !is_user_defined_suffix(dialect, s + j, n - j)) {
            invalid_digit(j, a.base == 8);
            return j;
        }
        if (j < n && s[j] == '.') {
            check_separator(j, true);
            j++;
            a.base = 10;
            a.period = true;
            check_separator(j, false);
            j = skip_digits(j, 10);
        }
        if (j < n && (s[j] == 'e' || s[j] == 'E')) {
            a.base = 10;
            j = exponent_part(j);
        }
        return j;
    };

    if (s[0] != '0') {
        /*
         * decimal-literal:
         *     nonzero-digit
         *     decimal-literal '''_opt digit
         */
        a.base = 10;
        i = skip_digits(0, 10);
        if (i < n)
            i = decimal_or_octal_rest(i);
    } else if ((s[1] == 'x' || s[1] == 'X') &&
               (is_hexadecimal_digit(s[2]) || s[2] == '.')) {
        /*
         * hexadecimal-literal:
         *     hexadecimal-prefix hexadecimal-digit-sequence
         *
         * hexadecimal-floating-point-literal:
         *     hexadecimal-prefix hexadecimal-fractional-constant binary-exponent-part floating-point-suffix_opt
         *     hexadecimal-prefix hexadecimal-digit-sequence binary-exponent-part floating-point-suffix_opt
         */
        a.base = 16;
        a.digits_begin = i = 2;
        i = skip_digits(i, 16);
        bool significand_digits = contains_digits(2, i);
        if (i < n && s[i] == '.') {
            a.period = true;
            size_t fraction = ++i;
            i = skip_digits(i, 16);
            significand_digits |= contains_digits(fraction, i);
            if (significand_digits)
                check_separator(fraction, false);
        }
        if (!significand_digits) {
            /* [lex.fcon]: the significand needs a hexadecimal-digit */
            findings.add({.problem = LiteralProblem::HexadecimalRequires,
                          .choice = 1,
                          .at = static_cast<uint32_t>(i)});
            return false;
        }
        if (i < n && (s[i] == 'p' || s[i] == 'P')) {
            i = exponent_part(i);
            if (findings.error)
                return false;
            findings.add({.problem = LiteralProblem::HexadecimalFloating,
                          .error = false});
        } else if (a.period) {
            /* "hexadecimal-prefix hexadecimal-fractional-constant
               binary-exponent-part": the exponent is not optional */
            findings.add({.problem = LiteralProblem::HexadecimalRequires,
                          .at = static_cast<uint32_t>(i)});
        }
    } else if ((s[1] == 'b' || s[1] == 'B') && (s[2] == '0' || s[2] == '1')) {
        /*
         * binary-literal:
         *     '0b' binary-digit
         *     '0B' binary-digit
         *     binary-literal '''_opt binary-digit
         *
         * C++14's (N3472) and C23's, an extension before.
         */
        findings.add(
            {.problem = LiteralProblem::BinaryLiteral, .error = false});
        a.base = 2;
        a.digits_begin = i = 2;
        i = skip_digits(i, 2);
        if (i < n && is_hexadecimal_digit(s[i]) &&
            !is_user_defined_suffix(dialect, s + i, n - i))
            invalid_digit(i, 2);
    } else if ((s[1] == 'o' || s[1] == 'O') && s[2] >= '0' && s[2] <= '7') {
        /* C2y's octal-prefix (N3353), clang's extension elsewhere */
        findings.add({.problem = LiteralProblem::OctalPrefix, .error = false});
        a.base = 8;
        a.digits_begin = i = 2;
        i = skip_digits(i, 8);
        if (i < n && is_digit(s[i]))
            invalid_digit(i, 1);
    } else {
        /*
         * octal-literal:
         *     '0'
         *     octal-literal '''_opt octal-digit
         *
         * or a decimal-floating-point-literal that starts with 0: 0.5, 09e1.
         */
        a.base = 8;
        i = skip_digits(1, 8);
        a.digits_begin = i != 1;
        if (i < n && is_digit(s[i])) {
            size_t end = skip_digits(i, 10);
            if (end < n && (s[end] == '.' || s[end] == 'e' || s[end] == 'E')) {
                i = end;
                a.base = 10;
            }
        }
        if (i < n)
            i = decimal_or_octal_rest(i);
    }
    if (findings.error)
        return false;

    a.suffix_begin = i;
    check_separator(i, true);
    if (findings.error)
        return false;
    a.floating = a.period || a.exponent;

    /*
     *     integer-suffix:
     *         unsigned-suffix long-suffix_opt
     *         unsigned-suffix long-long-suffix_opt
     *         long-suffix unsigned-suffix_opt
     *         long-long-suffix unsigned-suffix_opt
     *
     *     floating-point-suffix: one of
     *         'f l F L'
     *
     * with clang's extensions: z for size_t (P0330R8, C++23), f16 for
     * _Float16, the Microsoft integer suffixes i8 to Int128, and i and j for
     * GNU imaginary constants.
     */
    bool has_size = false;
    for (; i < n; i++) {
        char c = s[i];
        if ((c == 'f' || c == 'F') && a.floating && !has_size) {
            has_size = true;
            if (i + 2 < n && s[i + 1] == '1' && s[i + 2] == '6') {
                i += 2;
                a.float16_suffix = true;
            } else
                a.float_suffix = true;
            continue;
        }
        /* GNU's q and Q: a __float128 literal (no imaginary one: __complex
           __float128 is not implemented, so 1.0Qi stays an invalid suffix) */
        if ((c == 'q' || c == 'Q') && a.floating && !has_size && !a.imaginary) {
            has_size = true;
            a.quad_suffix = true;
            continue;
        }
        if ((c == 'u' || c == 'U') && !a.floating && !a.unsigned_suffix) {
            a.unsigned_suffix = true;
            continue;
        }
        if ((c == 'l' || c == 'L') && !has_size) {
            has_size = true;
            if (i + 1 < n && s[i + 1] == c) {
                if (a.floating)
                    break;
                a.long_long_suffix = true;
                i++;
            } else
                a.long_suffix = true;
            continue;
        }
        if ((c == 'z' || c == 'Z') && !a.floating && !has_size) {
            has_size = true;
            a.size_suffix = true;
            continue;
        }
        /* __wb and __uwb: clang's bit-precise integer literals in C++, C23's
           wb and uwb behind the implementation's reserved prefix */
        if (dialect.cplusplus && c == '_' && !a.floating && !has_size &&
            i + 2 < n && s[i + 1] == '_') {
            size_t j = i + 2;
            bool is_unsigned = false;
            if (j + 1 < n && (s[j] == 'u' || s[j] == 'U'))
                is_unsigned = true, j++;
            if (j + 1 < n && ((s[j] == 'w' && s[j + 1] == 'b') ||
                              (s[j] == 'W' && s[j + 1] == 'B'))) {
                has_size = a.bit_precise_suffix = true;
                a.unsigned_suffix |= is_unsigned;
                i = j + 1;
                continue;
            }
            break;
        }
        if (!dialect.cplusplus && !a.floating && !has_size && i + 1 < n &&
            ((c == 'w' && s[i + 1] == 'b') || (c == 'W' && s[i + 1] == 'B'))) {
            has_size = a.bit_precise_suffix = true;
            i++;
            continue;
        }
        if ((c == 'i' || c == 'I') && dialect.microsoft_suffixes &&
            !a.floating && i + 1 < n) {
            struct Suffix {
                const char *digits;
                uint8_t bits;
            };
            static constexpr auto microsoft =
                std::to_array<Suffix>({{.digits = "8", .bits = 8},
                                       {.digits = "16", .bits = 16},
                                       {.digits = "32", .bits = 32},
                                       {.digits = "64", .bits = 64},
                                       {.digits = "128", .bits = 128}});
            bool matched = false;
            for (const auto &m : microsoft) {
                size_t k = strlen(m.digits);
                if (i + k < n + 1 && !memcmp(s + i + 1, m.digits, k)) {
                    if (has_size)
                        break;
                    has_size = matched = true;
                    a.microsoft_integer_bits = m.bits;
                    i += k + 1;
                    break;
                }
            }
            if (matched)
                break;
        }
        if ((c == 'i' || c == 'I' || c == 'j' || c == 'J') && !a.imaginary &&
            !a.quad_suffix) {
            a.imaginary = true;
            continue;
        }
        break;
    }

    if (i != n || a.imaginary) {
        if (is_user_defined_suffix(dialect, s + a.suffix_begin,
                                   n - a.suffix_begin)) {
            if (!a.imaginary) {
                a.unsigned_suffix = a.long_suffix = a.long_long_suffix =
                    a.size_suffix = false;
                a.float_suffix = a.float16_suffix = a.bit_precise_suffix =
                    a.quad_suffix = false;
                a.microsoft_integer_bits = 0;
            }
            a.ud_suffix = true;
            return true;
        }
        if (i != n) {
            findings.add({.problem = LiteralProblem::InvalidSuffix,
                          .choice = a.floating,
                          .at = static_cast<uint32_t>(a.suffix_begin),
                          .spelled = {s + a.suffix_begin, n - a.suffix_begin}});
            return false;
        }
    }
    return true;
}

/* [lex.icon]/1: "the sequence of binary-digits, octal-digits, digits, or
   hexadecimal-digits is interpreted as a base N integer as shown in table
   Table 7; the lexically first digit of the sequence of digits is the most
   significant."  /1 Note 1: "The prefix and any optional separating single
   quotes are ignored when determining the value." */
common::UInt128 NumberSpelling::integer(bool *beyond_128_bits) const
{
    common::UInt128 value = 0;
    *beyond_128_bits = false;
    for (size_t i = digits_begin; i < suffix_begin; i++) {
        if (spelling[i] == '\'')
            continue;
        const auto digit =
            static_cast<unsigned>(common::hex_digit_value(spelling[i]));
        if (value > (~static_cast<common::UInt128>(0) - digit) / base)
            *beyond_128_bits = true;
        value = value * base + digit;
    }
    return value;
}

/*
 * One c-char or s-char at spelling[*i], which is not the closing quote:
 * advances *i past it.  An escape-sequence names a code unit, a
 * universal-character-name or an extended character names a code point, the
 * encoding turns into one or more code units ([lex.ccon]/8, [lex.string]/13).
 */
LiteralCharacter read_character(const char *s, size_t n, size_t *i,
                                uint32_t largest, const LiteralDialect &dialect,
                                LiteralFindings &findings)
{
    LiteralCharacter c;
    size_t start = *i;
    auto here = static_cast<uint32_t>(start);
    auto first = static_cast<unsigned char>(s[start]);

    /* the rules for the character a universal-character-name designates
       ([lex.charset]/2), for \u, \U and \N alike */
    auto designated = [&](uint32_t value) {
        /* [lex.charset]/2: "The program is ill-formed if that number is not
           a code point or if it is a surrogate code point." */
        if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
            findings.add(
                {.problem = LiteralProblem::UniversalNameInvalid, .at = here});
            c.error = true;
            return c;
        }
        /* [lex.charset]/2: "If a universal-character-name outside the
           c-char-sequence, s-char-sequence, or r-char-sequence of a
           character-literal or string-literal ... corresponds to a control
           character or to a character in the basic source character set,
           the program is ill-formed."  Inside a literal it is allowed since
           C++11; C++03 forbade it everywhere ($ @ ` are not basic). */
        if (value < 0xA0 && value != '$' && value != '@' && value != '`') {
            LiteralFinding named = {
                .problem = LiteralProblem::UniversalNameControl,
                .error = !dialect.universal_names_of_basic_characters,
                .at = here};
            if (value >= 0x20 && value < 0x7F) {
                named.problem = LiteralProblem::UniversalNameBasic;
                named.character = static_cast<char>(value);
            }
            findings.add(named);
            if (named.error) {
                c.error = true;
                return c;
            }
        }
        c.value = value;
        c.is_code_point = true;
        return c;
    };

    /* \x{, \o{ or \u{ has something but its digits and the '}' at s[j] */
    auto close_escape = [&](size_t j) {
        c.error = true;
        if (j < n)
            findings.add({.problem = LiteralProblem::InvalidEscapeDigit,
                          .at = here,
                          .spelled = {s + j, 1}});
        else
            findings.add(
                {.problem = LiteralProblem::UnclosedEscape, .at = here});
        while (j < n && s[j++] != '}') {
        }
        *i = j;
    };

    if (first != '\\') {
        /* a member of the basic source character set, or an extended
           character: [lex.phases]/1.1 made it a universal-character-name */
        uint32_t code_point = 0;
        uint32_t length =
            common::utf8_decode(static_cast<const unsigned char *>(
                                    static_cast<const void *>(s + start)),
                                static_cast<uint32_t>(n - start), &code_point);
        if (!length) {
            /* not UTF-8: the byte as it is, as clang (with a warning for an
               ordinary literal, an error otherwise) */
            c.invalid_encoding = true;
            c.value = first;
            *i = start + 1;
            return c;
        }
        c.value = code_point;
        c.is_code_point = true;
        *i = start + length;
        return c;
    }

    unsigned char e = 0;
    if (start + 1 < n)
        e = static_cast<unsigned char>(s[start + 1]);
    *i = start + 2;
    switch (e) {
    /* [lex.ccon]/6, Table 9: simple-escape-sequence */
    case '\'':
    case '"':
    case '?':
    case '\\':
        c.value = e;
        return c;
    case 'a':
        c.value = 7;
        return c;
    case 'b':
        c.value = 8;
        return c;
    case 'f':
        c.value = 12;
        return c;
    case 'n':
        c.value = 10;
        return c;
    case 'r':
        c.value = 13;
        return c;
    case 't':
        c.value = 9;
        return c;
    case 'v':
        c.value = 11;
        return c;
    case 'e':
    case 'E': {
        /* "Escape sequences in which the character following the backslash
           is not listed in Table 9 are conditionally-supported": GNU's \e is
           ESC */
        findings.add({.problem = LiteralProblem::NonstandardEscape,
                      .error = false,
                      .at = here,
                      .spelled = {s + start + 1, 1}});
        c.value = 27;
        return c;
    }
    case 'u':
    case 'U': {
        /* [lex.charset]/2 universal-character-name, and from C++23 \u{...} */
        size_t j = start + 2;
        uint32_t value = 0, digits = 0, want = 8;
        if (e == 'u')
            want = 4;
        bool delimited = e == 'u' && j < n && s[j] == '{';
        if (delimited)
            j++;
        while (j < n && is_hexadecimal_digit(s[j]) &&
               (delimited || digits < want)) {
            auto h = static_cast<unsigned char>(s[j++]);
            if (value > 0x10FFFF)
                value = 0x110000;
            else
                value = value << 4 |
                        static_cast<unsigned>(common::hex_digit_value(h));
            digits++;
        }
        if (delimited) {
            if (j >= n || s[j] != '}') {
                close_escape(j);
                return c;
            }
            j++;
            if (!digits) {
                findings.add(
                    {.problem = LiteralProblem::EmptyEscape, .at = here});
                c.error = true;
                *i = j;
                return c;
            }
        } else if (digits != want) {
            /* "'\u' hex-quad": no hexadecimal-digit at all, or too few */
            if (!digits)
                findings.add({.problem = LiteralProblem::NoHexadecimalDigits,
                              .at = here,
                              .spelled = {s + start + 1, 1}});
            else
                findings.add(
                    {.problem = LiteralProblem::UniversalNameIncomplete,
                     .at = here});
            c.error = true;
            *i = j;
            return c;
        }
        *i = j;
        c = designated(value);
        if (delimited && !c.error)
            findings.add(
                {.problem = LiteralProblem::DelimitedEscape, .error = false});
        return c;
    }
    case 'N': {
        /*
         * P2071R2 (C++23), clang's extension before:
         *
         *     named-universal-character:
         *         '\N{' n-char-sequence '}'
         */
        size_t j = start + 2;
        if (j >= n || s[j] != '{') {
            findings.add({.problem = LiteralProblem::MissingBrace,
                          .at = here,
                          .spelled = "N"});
            c.error = true;
            return c;
        }
        size_t close = j + 1;
        while (close < n && s[close] != '}')
            close++;
        if (close >= n) {
            findings.add({.problem = LiteralProblem::UniversalNameIncomplete,
                          .at = here});
            c.error = true;
            *i = close;
            return c;
        }
        *i = close + 1;
        if (close == j + 1) {
            findings.add({.problem = LiteralProblem::EmptyEscape, .at = here});
            c.error = true;
            return c;
        }
        uint32_t value = code_point_of_unicode_name(s + j + 1, close - j - 1);
        if (value == UINT32_MAX) {
            /* at the name, after \N{ */
            findings.add({.problem = LiteralProblem::UnknownName,
                          .at = static_cast<uint32_t>(j + 1),
                          .spelled = {s + j + 1, close - j - 1}});
            c.error = true;
            return c;
        }
        c = designated(value);
        if (!c.error)
            findings.add({.problem = LiteralProblem::DelimitedEscape,
                          .error = false,
                          .choice = 1});
        return c;
    }
    case 'x':
    case 'o': {
        /* [lex.ccon]/7: "The escape \xhhh consists of the backslash followed
           by x followed by one or more hexadecimal digits that are taken to
           specify the value of the desired character.  There is no limit to
           the number of digits in a hexadecimal sequence."  \x{...} and
           \o{...} are C++23's (P2290R3). */
        size_t j = start + 2;
        bool delimited = j < n && s[j] == '{';
        unsigned base = 8;
        if (e == 'x')
            base = 16;
        if (e == 'o' && !delimited) {
            findings.add({.problem = LiteralProblem::MissingBrace,
                          .at = here,
                          .spelled = "o"});
            c.error = true;
            return c;
        }
        if (delimited)
            j++;
        uint64_t value = 0;
        bool overflow = false;
        size_t digits = 0;
        for (; j < n; j++) {
            auto h = static_cast<unsigned char>(s[j]);
            unsigned v = 0;
            if (base == 16 && is_hexadecimal_digit(h))
                v = static_cast<unsigned>(common::hex_digit_value(h));
            else if (base == 8 && h >= '0' && h <= '7')
                v = h - '0';
            else
                break;
            overflow |= value >> 60 != 0;
            value = value * base + v;
            digits++;
        }
        if (delimited) {
            if (j >= n || s[j] != '}') {
                close_escape(j);
                return c;
            }
            j++;
            if (!digits) {
                findings.add(
                    {.problem = LiteralProblem::EmptyEscape, .at = here});
                c.error = true;
                *i = j;
                return c;
            }
            findings.add(
                {.problem = LiteralProblem::DelimitedEscape, .error = false});
        } else if (!digits) {
            findings.add({.problem = LiteralProblem::NoHexadecimalDigits,
                          .at = here,
                          .spelled = "x"});
            c.error = true;
            *i = j;
            return c;
        }
        *i = j;
        /* [lex.ccon]/7 Note 4: a value outside the range of the type is
           ill-formed for u8, u, U; implementation-defined (an error here, as
           clang) for the others */
        if (overflow || value > largest) {
            findings.add({.problem = LiteralProblem::EscapeTooLarge,
                          .choice = base != 16,
                          .at = here});
            c.error = true;
        }
        c.value = static_cast<uint32_t>(value);
        return c;
    }
    default:
        if (e >= '0' && e <= '7') {
            /* [lex.ccon]/7: "The escape \ooo consists of the backslash
               followed by one, two, or three octal digits" */
            size_t j = start + 1;
            uint32_t value = 0;
            for (int k = 0; k < 3 && j < n && s[j] >= '0' && s[j] <= '7'; k++)
                value = value * 8 + static_cast<uint32_t>(s[j++] - '0');
            *i = j;
            if (value > largest) {
                findings.add({.problem = LiteralProblem::EscapeTooLarge,
                              .choice = 1,
                              .at = here});
                c.error = true;
            }
            c.value = value;
            return c;
        }
        /* [lex.ccon]/6: conditionally-supported; clang warns and takes the
           character itself */
        findings.add({.problem = LiteralProblem::UnknownEscape,
                      .error = false,
                      .at = here,
                      .spelled = {s + start + 1, 1}});
        c.value = e;
        return c;
    }
}

} // namespace lex
