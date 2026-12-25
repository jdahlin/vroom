/*
 * identifier.cpp: [lex.name] Identifiers.
 *
 *     identifier:
 *         identifier-nondigit
 *         identifier identifier-nondigit
 *         identifier digit
 *
 *     identifier-nondigit:
 *         nondigit
 *         universal-character-name
 *
 * [lex.name]/1 (n4861) allows the universal-character-names of Table 2 and
 * forbids those of Table 3 initially.  C++23 replaced both tables with
 * Unicode's XID_Start and XID_Continue (P1949R7, "C++ Identifier Syntax using
 * Unicode Standard Annex 31"), and clang applies that paper in every mode as
 * a defect report, so this implementation does too: identifier.inc has the
 * two properties.  An extended character written in UTF-8 is, by
 * [lex.phases]/1.1, the universal-character-name that designates it.
 */
#include <algorithm>
#include <array>
#include <stdio.h>

#include "../cplusplus-internal.h"
#include "simd-search.h"

namespace cplusplus
{

#include "identifier.inc"

/*
 * UAX #31 section 7.1, the Mathematical Compatibility Notation Profile:
 * ID_Compat_Math_Start (partial differential, nabla, infinity and their bold
 * and italic forms) and ID_Compat_Math_Continue (superscript and subscript
 * digits and signs).  Not in [lex.name]; clang's extension, which only
 * changes programs that are ill-formed without it (a character of neither
 * XID property is a preprocessing token of its own, [lex.pptoken]/1).
 */
static constexpr CodePointRange mathematical_notation_start_ranges[] = {
    {.first = 0x2202, .last = 0x2202},   {.first = 0x2207, .last = 0x2207},
    {.first = 0x221E, .last = 0x221E},   {.first = 0x1D6C1, .last = 0x1D6C1},
    {.first = 0x1D6DB, .last = 0x1D6DB}, {.first = 0x1D6FB, .last = 0x1D6FB},
    {.first = 0x1D715, .last = 0x1D715}, {.first = 0x1D735, .last = 0x1D735},
    {.first = 0x1D74F, .last = 0x1D74F}, {.first = 0x1D76F, .last = 0x1D76F},
    {.first = 0x1D789, .last = 0x1D789}, {.first = 0x1D7A9, .last = 0x1D7A9},
    {.first = 0x1D7C3, .last = 0x1D7C3},
};
static constexpr CodePointRange mathematical_notation_continue_ranges[] = {
    {.first = 0x00B2, .last = 0x00B3}, {.first = 0x00B9, .last = 0x00B9},
    {.first = 0x2070, .last = 0x2070}, {.first = 0x2074, .last = 0x207E},
    {.first = 0x2080, .last = 0x208E},
};

static bool is_mathematical_notation(uint32_t code_point, bool first)
{
    return code_point_in(mathematical_notation_start_ranges,
                         sizeof mathematical_notation_start_ranges /
                             sizeof *mathematical_notation_start_ranges,
                         code_point) ||
           (!first &&
            code_point_in(mathematical_notation_continue_ranges,
                          sizeof mathematical_notation_continue_ranges /
                              sizeof *mathematical_notation_continue_ranges,
                          code_point));
}

/*
 * Characters an identifier may contain that look like a punctuator or are
 * invisible (clang's list, Lexer.cpp): a warning, since the identifier is
 * well-formed but unlikely to be meant.  0: invisible.
 */
static constexpr struct Homoglyph {
    uint32_t code_point;
    char looks_like;
} homoglyphs[] = {
    {.code_point = 0x00AD, .looks_like = 0},
    {.code_point = 0x01C3, .looks_like = '!'},
    {.code_point = 0x037E, .looks_like = ';'},
    {.code_point = 0x200B, .looks_like = 0},
    {.code_point = 0x200C, .looks_like = 0},
    {.code_point = 0x200D, .looks_like = 0},
    {.code_point = 0x2060, .looks_like = 0},
    {.code_point = 0x2061, .looks_like = 0},
    {.code_point = 0x2062, .looks_like = 0},
    {.code_point = 0x2063, .looks_like = 0},
    {.code_point = 0x2064, .looks_like = 0},
    {.code_point = 0x2212, .looks_like = '-'},
    {.code_point = 0x2215, .looks_like = '/'},
    {.code_point = 0x2216, .looks_like = '\\'},
    {.code_point = 0x2217, .looks_like = '*'},
    {.code_point = 0x2223, .looks_like = '|'},
    {.code_point = 0x2227, .looks_like = '^'},
    {.code_point = 0x2236, .looks_like = ':'},
    {.code_point = 0x223C, .looks_like = '~'},
    {.code_point = 0xA789, .looks_like = ':'},
    {.code_point = 0xFEFF, .looks_like = 0},
    {.code_point = 0xFF01, .looks_like = '!'},
    {.code_point = 0xFF03, .looks_like = '#'},
    {.code_point = 0xFF04, .looks_like = '$'},
    {.code_point = 0xFF05, .looks_like = '%'},
    {.code_point = 0xFF06, .looks_like = '&'},
    {.code_point = 0xFF08, .looks_like = '('},
    {.code_point = 0xFF09, .looks_like = ')'},
    {.code_point = 0xFF0A, .looks_like = '*'},
    {.code_point = 0xFF0B, .looks_like = '+'},
    {.code_point = 0xFF0C, .looks_like = ','},
    {.code_point = 0xFF0D, .looks_like = '-'},
    {.code_point = 0xFF0E, .looks_like = '.'},
    {.code_point = 0xFF0F, .looks_like = '/'},
    {.code_point = 0xFF1A, .looks_like = ':'},
    {.code_point = 0xFF1B, .looks_like = ';'},
    {.code_point = 0xFF1C, .looks_like = '<'},
    {.code_point = 0xFF1D, .looks_like = '='},
    {.code_point = 0xFF1E, .looks_like = '>'},
    {.code_point = 0xFF1F, .looks_like = '?'},
    {.code_point = 0xFF20, .looks_like = '@'},
    {.code_point = 0xFF3B, .looks_like = '['},
    {.code_point = 0xFF3C, .looks_like = '\\'},
    {.code_point = 0xFF3D, .looks_like = ']'},
    {.code_point = 0xFF3E, .looks_like = '^'},
    {.code_point = 0xFF5B, .looks_like = '{'},
    {.code_point = 0xFF5C, .looks_like = '|'},
    {.code_point = 0xFF5D, .looks_like = '}'},
    {.code_point = 0xFF5E, .looks_like = '~'},
};

/* the code point as clang names it in a diagnostic: <U+XXXX> */
VPRIV size_t format_code_point(uint32_t code_point, char out[12])
{
    return static_cast<size_t>(snprintf(out, 12, "%04X", code_point));
}

/*
 * An extended character (a universal-character-name, or written in UTF-8) in
 * an identifier, after the identifier's first element when `first` is
 * false: whether it is one, and the diagnostics of clang's extensions and
 * warnings for it.
 */
/* whether a code point may start an identifier (first) or continue one */
static bool identifier_character_allowed(const Lexer &l, uint32_t code_point,
                                         bool first)
{
    if (first)
        return l.is_identifier_start(code_point);
    return l.is_identifier_continue(code_point);
}

/* whether a code point is XID_Start (first) or XID_Continue */
static bool in_xid_ranges(uint32_t code_point, bool first)
{
    if (first)
        return code_point_in(xid_start_ranges,
                             sizeof xid_start_ranges / sizeof *xid_start_ranges,
                             code_point);
    return code_point_in(
        xid_continue_ranges,
        sizeof xid_continue_ranges / sizeof *xid_continue_ranges, code_point);
}

bool Lexer::accept_extended_identifier_character(uint32_t code_point,
                                                 bool first, SourceLocation at,
                                                 bool written_in_utf8)
{
    std::array<char, 12> hex{};
    if (identifier_character_allowed(*this, code_point, first)) {
        if (code_point >= 0x80 && !in_xid_ranges(code_point, first)) {
            size_t n = format_code_point(code_point, hex.data());
            diagnostics.issue(DiagnosticId::ExtMathematicalNotation, at)
                .text(hex.data(), n);
        }
        if (written_in_utf8)
            for (const Homoglyph &h : homoglyphs)
                if (h.code_point == code_point) {
                    size_t n = format_code_point(code_point, hex.data());
                    if (h.looks_like)
                        diagnostics
                            .issue(DiagnosticId::WarnUtf8SymbolHomoglyph, at)
                            .text(hex.data(), n)
                            .text(&h.looks_like, 1);
                    else
                        diagnostics
                            .issue(DiagnosticId::WarnUtf8SymbolZeroWidth, at)
                            .text(hex.data(), n);
                }
        return true;
    }
    return false;
}

/* [lex.name]/1: the characters outside the basic character set of an
   identifier the preprocessor took ([impl.clang]: any such character after its
   first is part of it, an error) */
void Lexer::check_extended_characters(const char *spelling, size_t n,
                                      SourceLocation at)
{
    for (size_t i = 0; i < n;) {
        uint32_t code_point = 0;
        size_t length = 0;
        bool utf8 = static_cast<unsigned char>(spelling[i]) >= 0x80;
        if (utf8)
            length = decode_utf8(bytes_of(spelling + i),
                                 static_cast<uint32_t>(n - i), &code_point);
        else if (spelling[i] == '\\')
            length = universal_character_name(spelling, n, i, &code_point);
        auto where = static_cast<SourceLocation>(at + i);
        if (!utf8 && !length && spelling[i] == '\\' && i + 3 < n &&
            spelling[i + 1] == 'N') {
            const char *name = spelling + i + 3;
            const void *close = memchr(name, '}', n - i - 3);
            size_t named = n - i - 3;
            if (close)
                named = static_cast<size_t>(static_cast<const char *>(close) -
                                            name);
            diagnostics.issue(DiagnosticId::ErrInvalidUcnName, where + 3)
                .text(name, named);
            i += 3 + named;
            continue;
        }
        /* [lex.charset]/2: (one by its number the preprocessor reports) */
        if (length && !utf8 && code_point < 0xa0 && spelling[i + 1] == 'N') {
            auto basic = static_cast<char>(code_point);
            if (code_point >= 0x20 && code_point < 0x7f)
                diagnostics.issue(DiagnosticId::ErrUcnEscapeBasicScs, where)
                    .text(&basic, 1);
            else
                diagnostics.issue(DiagnosticId::ErrUcnControlCharacter, where);
        }
        if (code_point >= 0xa0 && !accept_extended_identifier_character(
                                      code_point, i == 0, where, utf8)) {
            std::array<char, 12> hex{};
            size_t digits = format_code_point(code_point, hex.data());
            int start = 0;
            if (!i)
                start = 1;
            diagnostics
                    .issue(DiagnosticId::ErrCharacterNotAllowedIdentifier,
                           where)
                    .text(hex.data(), digits)
                << start;
        }
        i += std::max(length, size_t{1});
    }
}

bool Lexer::is_identifier_start(uint32_t code_point) const
{
    if (code_point < 0x80)
        return is_nondigit(static_cast<unsigned char>(code_point)) ||
               (code_point == '$' && behavior.dollar_in_identifier);
    if (is_mathematical_notation(code_point, true))
        return true;
    return code_point_in(xid_start_ranges,
                         sizeof xid_start_ranges / sizeof *xid_start_ranges,
                         code_point);
}

bool Lexer::is_identifier_continue(uint32_t code_point) const
{
    if (code_point < 0x80)
        return is_nondigit(static_cast<unsigned char>(code_point)) ||
               is_digit(static_cast<unsigned char>(code_point)) ||
               (code_point == '$' && behavior.dollar_in_identifier);
    if (is_mathematical_notation(code_point, false))
        return true;
    return code_point_in(
        xid_continue_ranges,
        sizeof xid_continue_ranges / sizeof *xid_continue_ranges, code_point);
}

/*
 * The longest identifier starting at `at` (whose first element the caller
 * has checked).  Each element is a nondigit or digit, '$', a
 * universal-character-name, or an extended character in UTF-8; the
 * identifier ends before the first character that is none of them.
 */
uint32_t Lexer::scan_identifier(uint32_t at, bool *spelling_differs)
{
    const unsigned char *p = file.physical_characters;
    bool first = true;
    for (;;) {
        unsigned char c = p[at];
        /* the common case: a run of physical nondigits and digits */
        if (is_nondigit(c) || is_digit(c)) {
            /* OPTIMIZATION: the rest of the run (simd-search.h) */
            at = lex_search(LexStop::Identifier, p, at + 1);
            first = false;
            continue;
        }
        TranslationCharacter t = peek(at);
        if (!t.extent)
            return at;
        if (t.character == '$' && behavior.dollar_in_identifier) {
            /* [lex.name]/1 has no '$': clang allows it as an extension */
            diagnostics.issue(DiagnosticId::ExtDollarInIdentifier, at);
        } else if (t.character == '\\') {
            uint32_t code_point = 0,
                     n = scan_universal_character_name(at, &code_point, false);
            /* [lex.name]/1: "Each universal-character-name in an identifier
               shall designate a character whose encoding in ISO/IEC 10646
               falls into one of the ranges specified in Table 2", which
               starts at U+00A8: one naming a basic or control character is
               no identifier-nondigit, but a preprocessing token of its own
               ([lex.charset]/2 makes it ill-formed) */
            if (!n || code_point < 0xA0 ||
                !identifier_character_allowed(*this, code_point, first))
                return at;
            accept_extended_identifier_character(code_point, first, at, false);
            scan_universal_character_name(at, &code_point, true);
            *spelling_differs |= n != t.extent; /* a splice inside it */
            at += n;
            first = false;
            continue;
        } else if (t.character >= 0x80) {
            uint32_t code_point = 0,
                     n = decode_utf8(p + at + t.extent - 1, file.size - at,
                                     &code_point);
            if (!n || !accept_extended_identifier_character(code_point, first,
                                                            at, true))
                return at;
            *spelling_differs |= t.extent != 1;
            at += t.extent - 1 + n;
            first = false;
            continue;
        } else if (!is_nondigit(t.character) && !is_digit(t.character))
            return at;
        if (t.extent != 1) {
            *spelling_differs = true;
            read(at);
        }
        at += t.extent;
        first = false;
    }
}

} // namespace cplusplus
