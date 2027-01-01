/*
 * pp-number.cpp: [lex.ppnumber] Preprocessing numbers: where one ends
 * (phase 3), and its analysis into the parts of an integer-literal or a
 * floating-point-literal (phase 7), which integer-literal.cpp and
 * floating-point-literal.cpp then give a type and a value.
 *
 *     pp-number:
 *         digit
 *         '.' digit
 *         pp-number digit
 *         pp-number identifier-nondigit
 *         pp-number ''' digit
 *         pp-number ''' nondigit
 *         pp-number 'e' sign
 *         pp-number 'E' sign
 *         pp-number 'p' sign
 *         pp-number 'P' sign
 *         pp-number '.'
 *
 * [lex.ppnumber]/1: "Preprocessing number tokens lexically include all
 * integer-literal tokens and all floating-point-literal tokens."
 * [lex.ppnumber]/2: "A preprocessing number does not have a type or a value;
 * it acquires both after a successful conversion to an integer-literal token
 * or a floating-point-literal token."
 */
module;

#include <array>
#include <string_view>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * The longest pp-number from `at` (a digit, or the '.' before one):
 * [lex.pptoken]/3.3, "the longest sequence of characters that could
 * constitute a preprocessing token".
 *
 * "pp-number 'p' sign" is C++17's, [diff.cpp14.lex]/2: "character sequences
 * like 0p+0 and 0e1_p+0 are three separate tokens each in C++ 2014, but one
 * single token in this International Standard."  Before C++17 this
 * implementation takes 'p' sign as an extension ([intro.compliance]/8) for
 * hexadecimal floating-point literals, only where no C++14 program is
 * well-formed: after 0x, before any '_' (0x1_p+1 is 0x1_p + 1, a
 * user-defined literal and an addition).
 */
uint32_t Lexer::scan_pp_number(uint32_t at, bool *spelling_differs)
{
    const unsigned char *p = file.physical_characters;
    TranslationCharacter first = peek(at), second = peek(at + first.extent);
    bool hexadecimal = first.character == '0' &&
                       (second.character == 'x' || second.character == 'X');
    bool underscore = false;
    unsigned char previous = 0;

    for (;;) {
        TranslationCharacter t = peek(at);
        if (!t.extent)
            return at;
        unsigned char c = t.character;
        bool take = false;

        /* pp-number digit, pp-number identifier-nondigit, pp-number '.' */
        if (is_digit(c) || is_nondigit(c) || c == '.' ||
            /* pp-number 'e' sign, 'E' sign */
            ((c == '+' || c == '-') && (previous == 'e' || previous == 'E')))
            // NOLINTNEXTLINE(bugprone-branch-clone): each form of pp-number, in the grammar's order
            take = true;
        /* pp-number 'p' sign, 'P' sign */
        else if ((c == '+' || c == '-') && (previous == 'p' || previous == 'P'))
            take = behavior.has(
                       LanguageFeature::HexadecimalFloatingPointLiterals) ||
                   (hexadecimal && !underscore);
        else if (c == '\'' && behavior.has(LanguageFeature::DigitSeparators)) {
            /* pp-number ''' digit, pp-number ''' nondigit: C++14's digit
               separators (N3781) */
            TranslationCharacter after = peek(at + t.extent);
            if (is_digit(after.character) || is_nondigit(after.character)) {
                diagnostics.issue(DiagnosticId::WarnCxx11CompatDigitSeparator,
                                  at);
                if (t.extent != 1)
                    read(at);
                *spelling_differs |= t.extent != 1 || after.extent != 1;
                underscore |= after.character == '_';
                at += t.extent + after.extent;
                previous = after.character;
                continue;
            }
        } else if (c == '$' && behavior.dollar_in_identifier) {
            /* clang's extension: '$' is an identifier-nondigit */
            take = true;
        } else if (c == '\\') {
            /* pp-number identifier-nondigit: a universal-character-name */
            uint32_t code_point = 0,
                     n = scan_universal_character_name(at, &code_point, false);
            if (!n || !is_identifier_continue(code_point))
                return at;
            scan_universal_character_name(at, &code_point, true);
            /* \uXXXX is 6 characters, \UXXXXXXXX 10 */
            uint32_t written = 6;
            if (code_point > 0xFFFF)
                written = 10;
            *spelling_differs |= n != (t.extent - 1) + written;
            at += n;
            previous = 0;
            continue;
        } else if (c >= 0x80) {
            uint32_t code_point = 0,
                     n = common::utf8_decode(p + at + t.extent - 1,
                                             file.size - at, &code_point);
            if (!n || !is_identifier_continue(code_point))
                return at;
            at += t.extent - 1 + n;
            previous = 0;
            continue;
        }
        if (!take)
            return at;
        if (t.extent != 1) {
            *spelling_differs = true;
            read(at);
        }
        underscore |= c == '_';
        previous = c;
        at += t.extent;
    }
}

bool is_valid_ud_suffix(const ImplementationDefinedBehavior &b, const char *s,
                        size_t n)
{
    return lex::is_user_defined_suffix(literal_dialect(b), s, n);
}

lex::LiteralDialect literal_dialect(const ImplementationDefinedBehavior &b)
{
    return {.cplusplus = true,
            .microsoft_suffixes = b.microsoft_extensions,
            .user_defined_suffixes =
                b.has(LanguageFeature::UserDefinedLiterals),
            .library_suffixes = b.has(LanguageFeature::LibraryUdSuffixes),
            .chrono_suffixes = b.has(LanguageFeature::ChronoUdSuffixes),
            .universal_names_of_basic_characters =
                b.has(LanguageFeature::
                          UniversalCharacterNamesForBasicCharactersInLiterals)};
}

/* the diagnostic of a finding in a literal; Count: none in this edition */
static DiagnosticId diagnostic_of(const ImplementationDefinedBehavior &b,
                                  const lex::LiteralFinding &finding)
{
    using lex::LiteralProblem;

    switch (finding.problem) {
    case LiteralProblem::SeparatorNotBetweenDigits:
        return DiagnosticId::ErrDigitSeparatorNotBetweenDigits;
    case LiteralProblem::InvalidDigit:
        return DiagnosticId::ErrInvalidDigit;
    case LiteralProblem::ExponentHasNoDigits:
        return DiagnosticId::ErrExponentHasNoDigits;
    case LiteralProblem::HexadecimalRequires:
        return DiagnosticId::ErrHexConstantRequires;
    case LiteralProblem::HexadecimalFloating:
        /* C++17's (P0245R1); clang takes them as an extension in the GNU
           modes */
        if (b.has(LanguageFeature::HexadecimalFloatingPointLiterals))
            return DiagnosticId::WarnCxx17HexLiteral;
        if (!b.gnu_extensions)
            return DiagnosticId::ExtHexLiteralInvalid;
        break;
    case LiteralProblem::BinaryLiteral:
        if (b.has(LanguageFeature::BinaryLiterals))
            return DiagnosticId::WarnCxx11CompatBinaryLiteral;
        return DiagnosticId::ExtBinaryLiteralCxx14;
    case LiteralProblem::OctalPrefix:
        return DiagnosticId::ExtCppOctalLiteral;
    case LiteralProblem::InvalidSuffix:
        return DiagnosticId::ErrInvalidSuffixConstant;
    case LiteralProblem::UniversalNameInvalid:
        return DiagnosticId::ErrUcnEscapeInvalid;
    case LiteralProblem::UniversalNameBasic:
        if (finding.error)
            return DiagnosticId::ErrUcnEscapeBasicScs;
        return DiagnosticId::WarnCxx98CompatLiteralUcnEscapeBasicScs;
    case LiteralProblem::UniversalNameControl:
        if (finding.error)
            return DiagnosticId::ErrUcnControlCharacter;
        return DiagnosticId::WarnCxx98CompatLiteralUcnControlCharacter;
    case LiteralProblem::UniversalNameIncomplete:
        return DiagnosticId::ErrUcnEscapeIncomplete;
    case LiteralProblem::NoHexadecimalDigits:
        return DiagnosticId::ErrHexEscapeNoDigits;
    case LiteralProblem::NonstandardEscape:
        return DiagnosticId::ExtNonstandardEscape;
    case LiteralProblem::UnknownEscape:
        return DiagnosticId::ExtUnknownEscape;
    case LiteralProblem::MissingBrace:
        return DiagnosticId::ErrDelimitedEscapeMissingBrace;
    case LiteralProblem::UnclosedEscape:
        return DiagnosticId::ErrExpected;
    case LiteralProblem::EmptyEscape:
        return DiagnosticId::ErrDelimitedEscapeEmpty;
    case LiteralProblem::InvalidEscapeDigit:
        return DiagnosticId::ErrDelimitedEscapeInvalid;
    case LiteralProblem::DelimitedEscape:
        if (!b.has(finding.choice
                       ? LanguageFeature::NamedUniversalCharacterNames
                       : LanguageFeature::DelimitedEscapeSequences))
            return DiagnosticId::ExtDelimitedEscapeSequence;
        break;
    case LiteralProblem::UnknownName:
        return DiagnosticId::ErrInvalidUcnName;
    case LiteralProblem::EscapeTooLarge:
        return DiagnosticId::ErrEscapeTooLarge;
    }
    return DiagnosticId::Count;
}

/* the findings in the literal at `at`, as clang words them */
void Lexer::report(const lex::LiteralFindings &findings, SourceLocation at)
{
    for (const lex::LiteralFinding &finding : findings) {
        DiagnosticId id = diagnostic_of(behavior, finding);
        if (id == DiagnosticId::Count)
            continue;
        DiagnosticMessage &issued = diagnostics.issue(id, at + finding.at);
        std::string_view text = finding.text();
        if (finding.problem == lex::LiteralProblem::UnclosedEscape)
            text = "'}'";
        if (!text.empty())
            issued.text(text.data(), text.size());
        /* (%select{constant|literal}: C++'s word) */
        if (finding.problem == lex::LiteralProblem::HexadecimalRequires)
            issued << 1;
        issued << static_cast<int>(finding.choice);
        if (finding.problem == lex::LiteralProblem::DelimitedEscape)
            issued << 0;
    }
}

bool Lexer::read_number(const OwnedBuffer &spelling, SourceLocation at,
                        lex::NumberSpelling &number)
{
    lex::LiteralFindings findings;
    bool read = lex::read_number(spelling.data(), spelling.size(),
                                 literal_dialect(behavior), number, findings);
    report(findings, at);
    return read;
}

} // namespace cplusplus

} // extern "C++"
