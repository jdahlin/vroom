/*
 * integer-literal.cpp: [lex.icon] Integer literals: the value and type of a
 * pp-number that pp-number.cpp read as an integer-literal.
 *
 *     integer-literal:
 *         binary-literal integer-suffix_opt
 *         octal-literal integer-suffix_opt
 *         decimal-literal integer-suffix_opt
 *         hexadecimal-literal integer-suffix_opt
 */
#include "common/format.h"
#include "common/int128.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <bit>
#include "../cplusplus-internal.h"

namespace cplusplus
{

namespace
{

/*
 * [lex.icon]/3: "The type of an integer-literal is the first type in the
 * list in Table 8 corresponding to its optional integer-suffix in which its
 * value can be represented."  The lists, by suffix, for a decimal-literal
 * and for the other integer-literals:
 *
 *     none      int, long int, long long int
 *               int, unsigned int, long int, unsigned long int, long long int, unsigned long long int
 *     u or U    unsigned int, unsigned long int, unsigned long long int
 *     l or L    long int, long long int
 *               long int, unsigned long int, long long int, unsigned long long int
 *     u and l   unsigned long int, unsigned long long int
 *     ll or LL  long long int
 *               long long int, unsigned long long int
 *     u and ll  unsigned long long int
 *
 * Each list is the six types from the suffix's rank on, without the unsigned
 * ones for a decimal-literal without u, without the signed ones with u.
 */
FundamentalType first_type_in_list(const ImplementationDefinedBehavior &b,
                                   const Lexer::PpNumberAnalysis &a,
                                   uint64_t value, bool *represented)
{
    static constexpr auto types = std::to_array<FundamentalType>({
        FundamentalType::Int,
        FundamentalType::UnsignedInt,
        FundamentalType::LongInt,
        FundamentalType::UnsignedLongInt,
        FundamentalType::LongLongInt,
        FundamentalType::UnsignedLongLongInt,
    });
    bool decimal = a.base == 10;
    *represented = true;
    int first = 0;
    if (a.long_long_suffix)
        first = 4;
    else if (a.long_suffix)
        first = 2;
    for (int i = first; i < 6; i++) {
        FundamentalType t = types[static_cast<size_t>(i)];
        bool is_signed = fundamental_type_is_signed(b, t);
        /* a u suffix allows only the unsigned types; without one a decimal
           literal only the signed ones */
        if (is_signed && a.unsigned_suffix)
            continue;
        if (!is_signed && decimal && !a.unsigned_suffix)
            continue;
        unsigned value_bits = fundamental_type_width(b, t) - is_signed;
        if (value_bits >= 64 || value >> value_bits == 0)
            return t;
    }
    *represented = false;
    return FundamentalType::UnsignedLongLongInt;
}

} // namespace

void Lexer::convert_integer_literal(const PpNumberAnalysis &a, Token &out)
{
    SourceLocation at = out.location;

    /* [lex.icon]/1: "the sequence of binary-digits, octal-digits, digits,
       or hexadecimal-digits is interpreted as a base N integer as shown in
       table Table 7; the lexically first digit of the sequence of digits is
       the most significant."  [lex.icon]/1 Note 1: "The prefix and any
       optional separating single quotes are ignored when determining the
       value."  [lex.icon]/2: "The hexadecimal-digits a through f and A
       through F have decimal values ten through fifteen." */
    /* the value in 128 bits: wide enough for every integer type and the
       widest bit-precise type here */
    common::UInt128 value = 0;
    bool beyond_128_bits = false;
    for (size_t i = a.digits_begin; i < a.suffix_begin; i++) {
        auto c = static_cast<unsigned char>(a.spelling[i]);
        if (c == '\'')
            continue;
        const auto digit = static_cast<unsigned>(common::hex_digit_value(c));
        if (value > (~static_cast<common::UInt128>(0) - digit) / a.base)
            beyond_128_bits = true;
        value = value * a.base + digit;
    }
    unsigned value_bits = 0;
    for (common::UInt128 v = value; v; v >>= 1)
        value_bits++;
    bool too_large = beyond_128_bits || value_bits > 64;
    out.literal = LiteralKind::IntegerLiteral;
    add_value(out).value = static_cast<uint64_t>(value);
    out.value_known = true;

    if (a.bit_precise_suffix) {
        /* C23 6.4.4.1: the width N of _BitInt(N) is the smallest that holds
           the value, with a sign bit for the signed type (whose N is at least
           2); clang's widest is BITINT_MAXWIDTH.  (Of a value of more than
           128 bits, one no smaller than its digits need) */
        unsigned width = value_bits + !a.unsigned_suffix;
        unsigned narrowest = 2;
        out.set_type(FundamentalType::BitPreciseInt);
        if (a.unsigned_suffix) {
            narrowest = 1;
            out.set_type(FundamentalType::UnsignedBitPreciseInt);
        }
        if (beyond_128_bits) {
            unsigned digits = 0;
            for (size_t i = a.digits_begin; i < a.suffix_begin; i++)
                digits += static_cast<unsigned>(a.spelling[i] != '\'');
            width = std::max(129U, digits * static_cast<unsigned>(
                                                std::bit_width(a.base - 1U)));
        }
        common::keep_max(width, narrowest);
        if (width > behavior.bit_precise_maximum_width) {
            diagnostics.issue(DiagnosticId::ErrIntegerLiteralTooLarge, at)
                << static_cast<int>(a.unsigned_suffix);
            out.value_known = false;
            return;
        }
        out.value_known = !too_large;
        return;
    }
    if (too_large) {
        /* [lex.icon]/4: "A program is ill-formed if one of its translation
           units contains an integer-literal that cannot be represented by
           any of the allowed types."  No extended integer type is wider than
           unsigned long long here. */
        DiagnosticId too_large_id = DiagnosticId::ErrIntegerLiteralTooLarge;
        if (a.size_suffix)
            too_large_id = DiagnosticId::ErrSizeTLiteralTooLarge;
        diagnostics.issue(too_large_id, at) << 1;
        out.set_type(FundamentalType::UnsignedLongLongInt);
        out.value_known = false;
        return;
    }
    if (a.size_suffix) {
        /* P0330R8 (C++23): z is the signed integer type corresponding to
           std::size_t, uz is std::size_t */
        DiagnosticId suffix_id = DiagnosticId::ExtCxx23SizeTSuffix;
        if (behavior.has(LanguageFeature::SizeTSuffix))
            suffix_id = DiagnosticId::WarnCxx20CompatSizeTSuffix;
        diagnostics.issue(suffix_id, at);
        out.set_type(FundamentalType::LongInt);
        if (a.unsigned_suffix)
            out.set_type(FundamentalType::UnsignedLongInt);
        if (!a.unsigned_suffix && value >> 63)
            diagnostics.issue(DiagnosticId::ErrSizeTLiteralTooLarge, at) << 0;
        return;
    }
    bool represented = false;
    out.set_type(first_type_in_list(behavior, a, static_cast<uint64_t>(value),
                                    &represented));
    if (!represented)
        /* [lex.icon]/4: "If an integer-literal cannot be represented by any
           type in its list and an extended integer type can represent its
           value, it may have that extended integer type."  clang uses
           unsigned long long, as if the list had it, with a warning. */
        diagnostics.issue(DiagnosticId::ExtIntegerLiteralTooLargeForSigned, at);
}

} // namespace cplusplus
