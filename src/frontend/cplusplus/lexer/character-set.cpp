/*
 * character-set.cpp: [lex.charset] Character sets: universal-character-names,
 * and UTF-8, the encoding in which this implementation reads physical source
 * files ([lex.phases]/1.1 leaves the mapping implementation-defined).
 */
#include <algorithm>
#include "common/format.h"
#include "common/keep-extremum.h"
#include <array>
#include <stdio.h>

#include "../cplusplus-internal.h"

namespace cplusplus
{

VPRIV bool code_point_in(const CodePointRange *ranges, size_t count,
                         uint32_t code_point)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (code_point < ranges[mid].first)
            hi = mid;
        else if (code_point > ranges[mid].last)
            lo = mid + 1;
        else
            return true;
    }
    return false;
}

/* the well-formed UTF-8 sequences of Unicode Table 3-7: no overlong forms,
   no surrogates, nothing above U+10FFFF */
VPRIV uint32_t decode_utf8(const unsigned char *bytes, uint32_t available,
                           uint32_t *code_point)
{
    unsigned char b = bytes[0];
    uint32_t length = 0, value = 0;
    if (b < 0x80) {
        *code_point = b;
        return 1;
    }
    if (b >= 0xC2 && b <= 0xDF)
        length = 2, value = b & 0x1F;
    else if (b >= 0xE0 && b <= 0xEF)
        length = 3, value = b & 0x0F;
    else if (b >= 0xF0 && b <= 0xF4)
        length = 4, value = b & 0x07;
    else
        return 0;
    if (length > available)
        return 0;
    for (uint32_t i = 1; i < length; i++) {
        if ((bytes[i] & 0xC0) != 0x80)
            return 0;
        value = value << 6 | (bytes[i] & 0x3F);
    }
    static constexpr auto minimum =
        std::to_array<uint32_t>({0, 0, 0x80, 0x800, 0x10000});
    if (value < minimum[length] || value > 0x10FFFF ||
        (value >= 0xD800 && value <= 0xDFFF))
        return 0;
    *code_point = value;
    return length;
}

/*
 * [lex.charset]/2:
 *
 *     hex-quad:
 *         hexadecimal-digit hexadecimal-digit hexadecimal-digit hexadecimal-digit
 *
 *     universal-character-name:
 *         '\u' hex-quad
 *         '\U' hex-quad hex-quad
 *
 * plus, from C++23 (P2290R3, an extension before it in clang),
 * '\u{' simple-hexadecimal-digit-sequence '}'.
 *
 * `at` is the position of the backslash.  Returns the number of physical
 * characters of the universal-character-name and its code point, or 0 if
 * there is none, in which case the backslash is a preprocessing token of its
 * own (with `issue`, after a warning as clang gives).  The checks of an
 * identifier's universal-character-names ([lex.name]/1) are the caller's.
 */
uint32_t Lexer::scan_universal_character_name(uint32_t at, uint32_t *code_point,
                                              bool issue)
{
    TranslationCharacter backslash = peek(at);
    uint32_t p = at + backslash.extent;
    TranslationCharacter kind = peek(p);
    if (backslash.character != '\\' ||
        (kind.character != 'u' && kind.character != 'U' &&
         kind.character != 'N'))
        return 0;
    if (kind.character == 'N') {
        /* P2071R2 named-universal-character: '\N{' n-char-sequence '}',
           C++23's, clang's extension before */
        uint32_t q = at + backslash.extent + kind.extent;
        TranslationCharacter open = peek(q);
        if (open.character != '{')
            return 0;
        q += open.extent;
        char name[128];
        size_t length = 0;
        for (;;) {
            TranslationCharacter t = peek(q);
            if (!t.extent || t.character == '\n' || t.character == '\r' ||
                length == sizeof name)
                return 0;
            q += t.extent;
            if (t.character == '}')
                break;
            name[length++] = static_cast<char>(t.character);
        }
        uint32_t value = UINT32_MAX;
        if (length)
            value = code_point_of_unicode_name(name, length);
        if (issue) {
            if (value == UINT32_MAX)
                diagnostics.issue(DiagnosticId::ErrInvalidUcnName, at)
                    .text(name, length);
            else if (!behavior.has(
                         LanguageFeature::NamedUniversalCharacterNames))
                diagnostics.issue(DiagnosticId::ExtDelimitedEscapeSequence, at)
                    << 1 << 0;
        }
        if (value == UINT32_MAX)
            return 0;
        *code_point = value;
        return q - at;
    }
    p += kind.extent;
    uint32_t digits = 8, value = 0, found = 0;
    if (kind.character == 'u')
        digits = 4;
    bool delimited = kind.character == 'u' && peek(p).character == '{';
    if (delimited)
        p += peek(p).extent;
    for (;;) {
        TranslationCharacter d = peek(p);
        if (!is_hexadecimal_digit(d.character) ||
            (!delimited && found == digits))
            break;
        const auto v = static_cast<unsigned>(
            common::hex_digit_value(static_cast<int>(d.character)));
        if (value > 0x10FFFF)
            value = 0x110000; /* stays out of range */
        else
            value = value << 4 | v;
        found++;
        p += d.extent;
    }
    if (delimited) {
        TranslationCharacter close = peek(p);
        if (close.character != '}' || !found) {
            DiagnosticId unfinished = DiagnosticId::WarnDelimitedUcnEmpty;
            if (found)
                unfinished = DiagnosticId::WarnDelimitedUcnIncomplete;
            if (issue && !diagnostics.suppressed)
                diagnostics.issue(unfinished, at) << "u";
            return 0;
        }
        p += close.extent;
        if (issue && !behavior.has(LanguageFeature::DelimitedEscapeSequences))
            diagnostics.issue(DiagnosticId::ExtDelimitedEscapeSequence, at)
                << 0 << 1;
    } else if (found != digits) {
        if (issue && !diagnostics.suppressed) {
            if (!found) {
                char k = static_cast<char>(kind.character);
                diagnostics.issue(DiagnosticId::WarnUcnEscapeNoDigits, at)
                    .text(&k, 1);
            } else
                diagnostics.issue(DiagnosticId::WarnUcnEscapeIncomplete, at);
        }
        return 0;
    }
    /* "The program is ill-formed if that number is not a code point or if it
       is a surrogate code point." */
    if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
        if (issue)
            diagnostics.issue(DiagnosticId::ErrUcnEscapeInvalid, at);
    }
    *code_point = value;
    return p - at;
}

/*
 * The characters of Unicode's White_Space property beyond [lex.charset]/1's
 * five (and U+180E, White_Space before Unicode 6.3).  [lex.pptoken]/2's white
 * space is only "space, horizontal tab, new-line, vertical tab, and
 * form-feed", so U+00A0 is a preprocessing token of the last category and
 * the program is ill-formed ([lex.pptoken]/1); clang, and this
 * implementation, take it as white space after a warning, an extension
 * ([intro.compliance]/8) that changes only ill-formed programs.
 */
VPRIV bool is_unicode_white_space(uint32_t code_point)
{
    static constexpr CodePointRange white_space[] = {
        {.first = 0x0085, .last = 0x0085}, {.first = 0x00A0, .last = 0x00A0},
        {.first = 0x1680, .last = 0x1680}, {.first = 0x180E, .last = 0x180E},
        {.first = 0x2000, .last = 0x200A}, {.first = 0x2028, .last = 0x2029},
        {.first = 0x202F, .last = 0x202F}, {.first = 0x205F, .last = 0x205F},
        {.first = 0x3000, .last = 0x3000},
    };
    return code_point_in(white_space, sizeof white_space / sizeof *white_space,
                         code_point);
}

} // namespace cplusplus
