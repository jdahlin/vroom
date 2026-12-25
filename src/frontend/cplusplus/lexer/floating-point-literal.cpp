/*
 * floating-point-literal.cpp: [lex.fcon] Floating-point literals: the type and
 * value of a pp-number that pp-number.cpp read as a floating-point-literal.
 *
 *     floating-point-literal:
 *         decimal-floating-point-literal
 *         hexadecimal-floating-point-literal
 */
#include "common/int128.h"
#include <array>
#include <bit>
#include "frontend/cplusplus/c-headers.h"

#include "../cplusplus-internal.h"

namespace cplusplus
{

namespace
{

/* a floating-point type's format ([basic.fundamental]/12): fraction bits,
   the largest biased exponent, the bias; and the extreme values clang names
   in its range diagnostics */
struct FloatingPointFormat {
    int fraction_bits, maximum_exponent, bias;
    const char *maximum, *minimum;
};

FloatingPointFormat format_of(const ImplementationDefinedBehavior &b,
                              FundamentalType type)
{
    switch (type) {
    case FundamentalType::Float16:
        return {.fraction_bits = 10,
                .maximum_exponent = 0x1F,
                .bias = 15,
                .maximum = "6.5504E+4",
                .minimum = "5.9604645E-8"};
    case FundamentalType::Float:
        return {.fraction_bits = 23,
                .maximum_exponent = 0xFF,
                .bias = 127,
                .maximum = "3.40282347E+38",
                .minimum = "1.40129846E-45"};
    case FundamentalType::Float128:
        return {.fraction_bits = 112,
                .maximum_exponent = 0x7FFF,
                .bias = 16383,
                .maximum = "1.18973149535723176508575932662800702E+4932",
                .minimum = "6.47517511943802511092443895822764655E-4966"};
    case FundamentalType::LongDouble:
        if (b.long_double_fraction_bits == 112)
            return {.fraction_bits = 112,
                    .maximum_exponent = 0x7FFF,
                    .bias = 16383,
                    .maximum = "1.18973149535723176508575932662800702E+4932",
                    .minimum = "6.47517511943802511092443895822764655E-4966"};
        if (b.long_double_fraction_bits == VSOFTFLOAT_X87_80)
            return {.fraction_bits = VSOFTFLOAT_X87_80,
                    .maximum_exponent = 0x7FFF,
                    .bias = 16383,
                    .maximum = "1.18973149535723176502E+4932",
                    .minimum = "3.64519953188247460253E-4951"};
        [[fallthrough]];
    default:
        return {.fraction_bits = 52,
                .maximum_exponent = 0x7FF,
                .bias = 1023,
                .maximum = "1.7976931348623157E+308",
                .minimum = "4.9406564584124654E-324"};
    }
}

/*
 * The scaled value rounded once, to nearest with ties to even, into a format.
 * The parser rounds to a number of fraction bits within binary128's exponent
 * range; a value below the format's smallest normal has fewer bits in the
 * format (a subnormal), so it is parsed again at exactly that many, then
 * moved into the format, which no longer rounds.
 */
common::UInt128 round_to_format_exactly(const char *s, size_t n,
                                        const FloatingPointFormat &f);

common::UInt128 round_to_format(RoundedLiterals *cache, const char *s, size_t n,
                                const FloatingPointFormat &f)
{
    if (!cache || n > sizeof cache->slots[0].spelling)
        return round_to_format_exactly(s, n, f);
    uint32_t h = static_cast<uint32_t>(f.fraction_bits) * 0x9E3779B1u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ static_cast<unsigned char>(s[i])) * 0x01000193u;
    RoundedLiterals::Slot &r = cache->slots[h >> 24];
    if (r.length == n && r.fraction_bits == f.fraction_bits &&
        !memcmp(r.spelling.data(), s, n))
        return r.bits;
    r.bits = round_to_format_exactly(s, n, f);
    r.fraction_bits = f.fraction_bits;
    r.length = static_cast<uint8_t>(n);
    memcpy(r.spelling.data(), s, n);
    return r.bits;
}

common::UInt128 round_to_format_exactly(const char *s, size_t n,
                                        const FloatingPointFormat &f)
{
    common::UInt128 wide =
        common::softfloat_parse_with_precision(s, n, f.fraction_bits);
    /* (binary128's exponents are those of x87's and binary128's own values:
       the parse rounded once, subnormals too, and the result is binary128's
       layout) */
    if (f.fraction_bits == 112 || f.fraction_bits == VSOFTFLOAT_X87_80)
        return wide;
    int exponent =
        static_cast<int>((wide >> 112) & 0x7FFF) - 16383; /* unbiased */
    int minimum_exponent = 1 - f.bias;                    /* of a normal */
    if (wide && exponent < minimum_exponent) {
        int subnormal_bits = f.fraction_bits - (minimum_exponent - exponent);
        if (subnormal_bits >= 0)
            wide = common::softfloat_parse_with_precision(s, n, subnormal_bits);
        else if (subnormal_bits == -1) {
            /* about half the smallest subnormal 2^k (the coarse parse may
               have rounded up to it): the nearest is 2^k above 2^(k-1), 0 at
               or below it (exactly 2^(k-1) is a tie, to the even 0) */
            common::UInt128 full =
                common::softfloat_parse_with_precision(s, n, 112);
            int full_exponent =
                static_cast<int>((full >> 112) & 0x7FFF) - 16383;
            bool above_half =
                full_exponent > exponent ||
                (full_exponent == exponent &&
                 (full & ((static_cast<common::UInt128>(1) << 112) - 1)) != 0);
            if (above_half)
                return 1;
            return 0;
        } else
            return 0;
    }
    return common::softfloat_truncate(wide, f.fraction_bits, f.maximum_exponent,
                                      f.bias);
}

} // namespace

/*
 * [lex.fcon]/1: "The type of a floating-point-literal is determined by its
 * floating-point-suffix as specified in Table 10":
 *
 *     none      double
 *     f or F    float
 *     l or L    long double
 *
 * and clang's f16 for _Float16, an extended floating-point type
 * ([basic.fundamental]/12) on this target.
 */
void Lexer::convert_floating_point_literal(const PpNumberAnalysis &a,
                                           Token &out)
{
    out.literal = LiteralKind::FloatingPointLiteral;
    /* ([lex.ext]/4: "the literal L is treated as a call of the form
       operator "" X(fL)") */
    if (a.float_suffix && !a.ud_suffix)
        out.set_type(FundamentalType::Float);
    else if (a.long_suffix || a.ud_suffix)
        out.set_type(FundamentalType::LongDouble);
    else if (a.float16_suffix)
        out.set_type(FundamentalType::Float16);
    else if (a.quad_suffix)
        out.set_type(FundamentalType::Float128);
    else
        out.set_type(FundamentalType::Double);

    /*
     * [lex.fcon]/2: "In the significand, the sequence of digits or
     * hexadecimal-digits and optional period are interpreted as a base N real
     * number s ... Any optional separating single quotes are ignored when
     * determining the value. ... The scaled value of the literal is s x 10^e
     * for a decimal-floating-point-literal and s x 2^e for a
     * hexadecimal-floating-point-literal."
     */
    std::array<char, 512> significand_and_exponent;
    size_t n = 0;
    bool nonzero = false;
    bool in_exponent = false;
    for (size_t i = 0;
         i < a.suffix_begin && n + 1 < sizeof significand_and_exponent; i++) {
        char c = a.spelling[i];
        if (c == '\'')
            continue;
        if (i >= 2 && (c == 'e' || c == 'E' || c == 'p' || c == 'P') &&
            (a.base == 10 || c == 'p' || c == 'P'))
            in_exponent = true;
        if (!in_exponent &&
            ((c >= '1' && c <= '9') ||
             (a.base == 16 && i >= 2 &&
              is_hexadecimal_digit(static_cast<unsigned char>(c)) && c != '0')))
            nonzero = true;
        significand_and_exponent[n++] = c;
    }
    if (a.suffix_begin >= sizeof significand_and_exponent)
        return; /* the value of a longer one is left unknown */

    /*
     * [lex.fcon]/3: "If the scaled value is not in the range of
     * representable values for its type, the program is ill-formed.
     * Otherwise, the value of a floating-point-literal is the scaled value if
     * representable, else the larger or smaller representable value nearest
     * the scaled value, chosen in an implementation-defined manner."  This
     * implementation chooses the nearest, ties to even (IEEE 754
     * roundTiesToEven), and, as clang, only warns out of range.
     */
    FloatingPointFormat f = format_of(behavior, out.type());
    common::UInt128 bits = round_to_format(
        rounded_literals, significand_and_exponent.data(), n, f);
    /* the literal has no sign: its bits are its magnitude */
    int exponent_at = f.fraction_bits;
    if (f.fraction_bits == VSOFTFLOAT_X87_80)
        exponent_at = 112;
    common::UInt128 infinity = static_cast<common::UInt128>(f.maximum_exponent)
                               << exponent_at;
    std::array<char, 32> type_name;
    int type_length = snprintf(type_name.data(), sizeof type_name, "'%s'",
                               fundamental_type_name(out.type()));
    if (bits == infinity)
        diagnostics.issue(DiagnosticId::WarnFloatOverflow, out.location)
                .text(type_name.data(), static_cast<size_t>(type_length))
            << f.maximum;
    else if (bits == 0 && nonzero)
        diagnostics.issue(DiagnosticId::WarnFloatUnderflow, out.location)
                .text(type_name.data(), static_cast<size_t>(type_length))
            << f.minimum;
    LiteralValue &v = add_value(out);
    if (out.type() == FundamentalType::LongDouble ||
        out.type() == FundamentalType::Float128) {
        /* (binary128 for a __float128, the target's long double otherwise) */
        int exact_bits = behavior.long_double_fraction_bits;
        if (out.type() == FundamentalType::Float128)
            exact_bits = 112;
        uint64_t narrow = static_cast<uint64_t>(
            round_to_format(rounded_literals, significand_and_exponent.data(),
                            n, format_of(behavior, FundamentalType::Double)));
        auto d = std::bit_cast<double>(narrow);
        /* (a long double that is a double, as on Windows, rounds, underflows and overflows as a double) */
        bool is_double =
            out.type() == FundamentalType::LongDouble &&
            exact_bits ==
                format_of(behavior, FundamentalType::Double).fraction_bits;
        if (is_double ||
            common::softfloat_of_double(d) ==
                common::softfloat_parse_with_precision(
                    significand_and_exponent.data(), n, exact_bits)) {
            v.long_double_bits = narrow;
            v.long_double_in_double = true;
        } else {
            common::F128U exact = common::softfloat_parse_with_precision(
                significand_and_exponent.data(), n, exact_bits);
            v.long_double_to_double_bits =
                std::bit_cast<uint64_t>(common::softfloat_to_double(exact));
            v.long_double_to_float_bits =
                std::bit_cast<uint32_t>(common::softfloat_to_float(exact));
            v.wide_bits_low = static_cast<uint64_t>(exact);
            v.wide_bits_high = static_cast<uint64_t>(exact >> 64);
        }
    }
    v.floating_bits_low = static_cast<uint64_t>(bits);
    v.floating_bits_high = static_cast<uint64_t>(bits >> 64);
    out.value_known = true;
}

} // namespace cplusplus
