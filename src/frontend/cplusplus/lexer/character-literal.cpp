/*
 * character-literal.cpp: [lex.ccon] Character literals: the meaning of a c-char
 * (also of an s-char, [lex.string]/13), and the value and type of a
 * character-literal (translation phases 5 and 7).
 *
 *     character-literal:
 *         encoding-prefix_opt ''' c-char-sequence '''
 *
 *     c-char:
 *         any member of the basic source character set except the single-quote ''', backslash '\', or new-line character
 *         escape-sequence
 *         universal-character-name
 *
 *     escape-sequence:
 *         simple-escape-sequence
 *         octal-escape-sequence
 *         hexadecimal-escape-sequence
 *
 * The execution character set ([lex.charset]/3) of this implementation is
 * Unicode: UTF-8 for char and char8_t, UTF-16 for char16_t, UTF-32 for
 * char32_t and the 32-bit wchar_t (UTF-16 for a 16-bit one).
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* the largest value one code unit of an encoding holds */
uint32_t largest_code_unit(const ImplementationDefinedBehavior &b,
                           EncodingPrefix prefix)
{
    switch (prefix) {
    case EncodingPrefix::Utf16:
        return 0xFFFF;
    case EncodingPrefix::U:
        return 0xFFFFFFFF;
    case EncodingPrefix::L:
        if (b.wchar_t_width >= 32)
            return 0xFFFFFFFF;
        return (1u << b.wchar_t_width) - 1;
    default:
        return 0xFF;
    }
}

lex::LiteralCharacter Lexer::evaluate_c_char(const char *s, size_t n, size_t *i,
                                             SourceLocation at,
                                             EncodingPrefix prefix)
{
    lex::LiteralFindings findings;
    lex::LiteralCharacter c =
        lex::read_character(s, n, i, largest_code_unit(behavior, prefix),
                            literal_dialect(behavior), findings);
    report(findings, at);
    return c;
}

/*
 * The value and type of a character-literal ([lex.ccon]/1-5), from its
 * spelling (without a ud-suffix).
 */
void Lexer::convert_character_literal(const char *spelling, size_t length,
                                      Token &out)
{
    EncodingPrefix prefix = out.prefix;
    SourceLocation at = out.location;
    size_t i = 0;
    while (i < length && spelling[i] != '\'')
        i++;
    i++;                     /* the opening quote */
    size_t end = length - 1; /* the closing quote */

    /* [lex.ccon]/2-5: what one code unit of each encoding can hold */
    uint32_t largest = 0;
    switch (prefix) {
    case EncodingPrefix::U8:
        largest = 0x7F;
        break;
    case EncodingPrefix::Utf16:
        largest = 0xFFFF;
        break;
    case EncodingPrefix::U:
        largest = 0x10FFFF;
        break;
    case EncodingPrefix::L:
        largest = largest_code_unit(behavior, prefix);
        break;
    default:
        /* a single c-char "representable in the execution character set" is
           one UTF-8 code unit: U+0000 to U+007F */
        largest = 0x7F;
        break;
    }

    /* the last c-char's value, and the multicharacter value: the code
       units one after the other, the last the least significant byte */
    uint32_t last = 0;
    uint64_t multicharacter = 0;
    bool multicharacter_too_long = false;
    size_t count = 0;
    bool error = false;
    while (i < end) {
        lex::LiteralCharacter c =
            evaluate_c_char(spelling, end, &i, at, prefix);
        error |= c.error;
        if (c.invalid_encoding) {
            if (prefix == EncodingPrefix::None)
                diagnostics.issue(DiagnosticId::WarnBadCharacterEncoding, at);
            else {
                diagnostics.issue(DiagnosticId::ErrBadCharacterEncoding, at);
                error = true;
            }
        } else if (c.is_code_point && !c.error && c.value > largest) {
            /* [lex.ccon]/2: "If the value is not representable with a single
               UTF-8 code unit, the program is ill-formed", the same in /3 for
               UTF-16; for the others clang makes it an error too */
            diagnostics.issue(DiagnosticId::ErrCharacterTooLarge, at);
            error = true;
        }
        last = c.value;
        multicharacter_too_long |= multicharacter >> 24 != 0;
        multicharacter = (multicharacter << 8 | (c.value & 0xFF)) & 0xFFFFFFFF;
        count++;
    }

    out.literal = LiteralKind::CharacterLiteral;
    switch (prefix) {
    case EncodingPrefix::U8:
        /* [lex.ccon]/2: "a character-literal of type char8_t"; before C++20
           (and with -fno-char8_t) char */
        if (behavior.char8_t_keyword)
            out.set_type(FundamentalType::Char8T);
        else
            out.set_type(FundamentalType::Char);
        break;
    case EncodingPrefix::Utf16:
        out.set_type(FundamentalType::Char16T);
        break;
    case EncodingPrefix::U:
        out.set_type(FundamentalType::Char32T);
        break;
    case EncodingPrefix::L:
        out.set_type(FundamentalType::WcharT);
        break;
    default:
        if (count > 1)
            out.set_type(FundamentalType::Int);
        else
            out.set_type(FundamentalType::Char);
        break;
    }

    if (count > 1) {
        if (prefix == EncodingPrefix::None) {
            /* [lex.ccon]/1: "A multicharacter literal ... is
               conditionally-supported, has type int, and has an
               implementation-defined value": the code units one after the
               other, the last the least significant byte, as GCC and clang */
            DiagnosticId multichar =
                DiagnosticId::WarnMulticharCharacterLiteral;
            if (count == 4)
                multichar = DiagnosticId::WarnFourCharCharacterLiteral;
            diagnostics.issue(multichar, at);
            if (multicharacter_too_long && !error)
                diagnostics.issue(DiagnosticId::WarnCharConstantTooLarge, at);
            add_value(out).value = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(multicharacter)));
            out.value_known = !error;
            return;
        }
        /* [lex.ccon]/2-4: "A UTF-8 character literal containing multiple
           c-chars is ill-formed", the same for UTF-16 and UTF-32; clang also
           for wide ones ([lex.ccon]/5 leaves them implementation-defined) */
        diagnostics.issue(DiagnosticId::ErrMulticharCharacterLiteral, at)
            << static_cast<int>(prefix != EncodingPrefix::L);
        error = true;
    }
    uint64_t value = last;
    /* [basic.fundamental]/7: a plain char that is signed sign-extends */
    if (out.type() == FundamentalType::Char && behavior.plain_char_is_signed &&
        (value & 0x80))
        value = static_cast<uint64_t>(
            static_cast<int64_t>(static_cast<int8_t>(value)));
    add_value(out).value = value;
    out.value_known = !error;
}

} // namespace cplusplus

} // extern "C++"
