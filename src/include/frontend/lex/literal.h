/*
 * literal.h: the spelling of number, character and string literals, for C
 * and C++: the parts of a number, the characters of a literal and what is
 * wrong with either, as findings that each front end reports in its words.
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "common/int128.h"

namespace lex
{

enum class LiteralProblem : uint8_t {
    SeparatorNotBetweenDigits, /* choice: 0 the start of the digits, 1 the end */
    InvalidDigit,              /* text; choice: 0 decimal, 1 octal, 2 binary */
    ExponentHasNoDigits,
    HexadecimalRequires, /* choice: 0 an exponent, 1 a significand */
    HexadecimalFloating, /* (well-formed, but not in every edition) */
    BinaryLiteral,       /* the same */
    OctalPrefix,         /* the same: 0o17 */
    InvalidSuffix,       /* text; choice: 0 an integer, 1 a floating constant */
    UniversalNameInvalid,
    UniversalNameBasic, /* text; an error or not by the edition */
    UniversalNameControl,
    UniversalNameIncomplete,
    NoHexadecimalDigits, /* text: the letter after the backslash */
    NonstandardEscape,   /* text */
    UnknownEscape,       /* text */
    MissingBrace,        /* text: the letter after the backslash */
    UnclosedEscape,
    EmptyEscape,
    InvalidEscapeDigit, /* text */
    DelimitedEscape,    /* choice: 0 \\x{}, \\o{}, \\u{}, 1 \\N{} */
    UnknownName,        /* text */
    EscapeTooLarge,     /* choice: 0 hexadecimal, 1 octal */
};

/* at: the offset in the spelling; text: of the spelling, or a character that
   an escape sequence names */
struct LiteralFinding {
    LiteralProblem problem = LiteralProblem::InvalidSuffix;
    bool error = true;
    uint8_t choice = 0;
    char character = 0;
    uint32_t at = 0;
    std::string_view spelled;
    std::string_view text() const
    {
        if (character)
            return {&character, 1};
        return spelled;
    }
};

/* what is found in one number, or one character: no more than a few */
struct LiteralFindings {
    std::array<LiteralFinding, 6> list;
    uint32_t count = 0;
    bool error = false;
    void add(const LiteralFinding &finding);
    const LiteralFinding *begin() const
    {
        return list.data();
    }
    const LiteralFinding *end() const
    {
        return list.data() + count;
    }
};

/* what the language makes of a spelling */
struct LiteralDialect {
    bool cplusplus = false;
    bool microsoft_suffixes = false;
    /* C++11's, those of the library, and C++20's d and y */
    bool user_defined_suffixes = false;
    bool library_suffixes = false;
    bool chrono_suffixes = false;
    /* a \\u may name a basic character */
    bool universal_names_of_basic_characters = true;
};

/* [lex.icon], [lex.fcon], C23 6.4.4: the parts of a number */
struct NumberSpelling {
    const char *spelling = "";
    size_t length = 0;
    /* [lex.icon]/1 Table 7: the base N of the digits (10 for a decimal
   floating-point-literal, 16 for a hexadecimal one) */
    unsigned base = 10;
    /* the digits without the prefix: [digits_begin, suffix_begin) */
    size_t digits_begin = 0, suffix_begin = 0;
    bool period = false, exponent = false, floating = false;
    /* integer-suffix and floating-point-suffix, and clang's extensions */
    bool unsigned_suffix = false, long_suffix = false, long_long_suffix = false;
    bool size_suffix = false, float_suffix = false, float16_suffix = false;
    bool quad_suffix = false; /* [ext:gnu_float128] q or Q: __float128 */
    bool imaginary = false, bit_precise_suffix = false;
    uint8_t microsoft_integer_bits = 0;
    /* [lex.ext]: the suffix is a ud-suffix */
    bool ud_suffix = false;

    /* the integer the digits spell, modulo 2^128 */
    common::UInt128 integer(bool *beyond_128_bits) const;
};

/* the parts `a` of s, NUL-terminated; false: it is no number, and a finding
   says why */
bool read_number(const char *s, size_t n, const LiteralDialect &dialect,
                 NumberSpelling &a, LiteralFindings &findings);

/* [lex.ext]/1, [over.literal]/1: whether s is a ud-suffix the dialect takes */
bool is_user_defined_suffix(const LiteralDialect &dialect, const char *s,
                            size_t n);

/* [lex.ccon], C23 6.4.4.4: one character of a literal */
struct LiteralCharacter {
    uint32_t value = 0;
    /* a character to encode, not a code unit an escape sequence gives */
    bool is_code_point = false;
    /* a byte that is not UTF-8: value is the byte */
    bool invalid_encoding = false;
    bool error = false;
};

/* the character at s[*i], which *i is advanced past; `largest`: the
   largest code unit of the literal's encoding */
LiteralCharacter read_character(const char *s, size_t n, size_t *i,
                                uint32_t largest, const LiteralDialect &dialect,
                                LiteralFindings &findings);

} // namespace lex
