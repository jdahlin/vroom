/*
 * Rounding an exactly known value to a binary floating format (as
 * vccrt_rounding says: to nearest, ties to even, but on arm64 Linux; with gradual
 * underflow and overflow) or to an
 * integer (toward zero, saturating).  Every helper that produces a floating
 * or integer result from a wider intermediate ends here.
 *
 * The value comes as vccrt_unpacked: significand * 2^(exponent - 127) with
 * bit 127 of the significand set, plus a sticky flag for nonzero bits
 * already dropped below it.  The formats keep at most 113 bits, so at least
 * 15 bits are dropped and the round bit is always inside the significand.
 */
#include "runtime-internal.h"

vccrt_rounded __vccrt_round(vccrt_unpacked u, vccrt_format f)
{
    vccrt_rounded r;
    int min_exponent = 1 - f.max_exponent;
    int drop = 128 - f.precision;
    int subnormal = u.exponent < min_exponent;
    int sticky = u.sticky;
    int round_bit;
    int rounding = vccrt_rounding(), away;
    vccrt_u128 kept;

    if (subnormal) {
        /* fewer bits are kept: the result's last bit has weight 2^(min_exponent - precision + 1) */
        int extra = min_exponent - u.exponent;
        drop = extra > 128 ? 129 : drop + extra;
    }
    if (drop > 128) {
        kept = 0;
        round_bit = 0;
        sticky = 1; /* the significand is nonzero */
    } else if (drop == 128) {
        kept = 0;
        round_bit = (int)(u.significand >> 127);
        sticky |= (u.significand << 1) != 0;
    } else {
        kept = u.significand >> drop;
        round_bit = (int)(u.significand >> (drop - 1)) & 1;
        sticky |= (u.significand << (129 - drop)) != 0;
    }
    if (rounding == VCCRT_TO_NEAREST)
        away = round_bit && (sticky || (kept & 1));
    else
        away = (round_bit || sticky) &&
               rounding == (u.negative ? VCCRT_DOWNWARD : VCCRT_UPWARD);
    if (away)
        kept++;
    /* (tiny before rounding, as arm64's instructions have it: IEEE 754, 7.5) */
    if (round_bit || sticky)
        vccrt_raise(subnormal ? VCCRT_INEXACT | VCCRT_UNDERFLOW
                              : VCCRT_INEXACT);
    if (subnormal) {
        /* rounding up to the smallest normal sets the leading bit */
        r.biased_exponent = (int)(kept >> (f.precision - 1)) & 1;
    } else {
        int exponent = u.exponent;
        if (kept >> f.precision) { /* carried out: 2^precision */
            kept >>= 1;
            exponent++;
        }
        r.biased_exponent = exponent + f.max_exponent;
        if (r.biased_exponent > 2 * f.max_exponent) {
            vccrt_raise(VCCRT_OVERFLOW | VCCRT_INEXACT);
            r.biased_exponent = 2 * f.max_exponent + 1;
            kept = 0;
            /* the largest finite number, when infinity is not in the direction (7.4) */
            if (rounding != VCCRT_TO_NEAREST &&
                rounding != (u.negative ? VCCRT_DOWNWARD : VCCRT_UPWARD)) {
                r.biased_exponent--;
                kept = ((vccrt_u128)1 << f.precision) - 1;
            }
        }
    }
    r.significand = kept;
    return r;
}

vccrt_unpacked __vccrt_integer_unpack(int negative, vccrt_u128 magnitude)
{
    vccrt_unpacked u;
    int zeros = vccrt_clz128(magnitude);
    u.negative = negative;
    u.significand = magnitude << zeros;
    u.exponent = 127 - zeros;
    u.sticky = 0;
    return u;
}

/* a finite value whose integer part the type does not have */
static int integer_out_of_range(const vccrt_unpacked *u, int bits,
                                int is_signed)
{
    if (u->exponent < 0)
        return 0;
    if (!is_signed)
        return u->negative || u->exponent >= bits;
    if (u->exponent < bits - 1)
        return 0;
    /* -2^(BITS-1) is one, with any fraction */
    return !u->negative || u->exponent >= bits ||
           (u->significand << 1) >> (129 - bits) != 0;
}

/*
 * KIND is what *_unpack returned (0 finite nonzero, 1 zero, 2 infinity,
 * 3 NaN).  The fraction is discarded.  A result out of range saturates:
 * the largest or smallest value for a signed type, by the sign (a NaN by
 * its sign bit too); for an unsigned type every negative value gives 0 and
 * a too large one all ones.  Within range this is C's conversion; outside it
 * C leaves the result undefined and this is the choice the usual runtime
 * makes for a magnitude of 2^BITS or more.
 */
vccrt_u128 __vccrt_integer_from(int kind, const vccrt_unpacked *u, int bits,
                                int is_signed)
{
    vccrt_u128 all_ones =
        bits == 128 ? ~(vccrt_u128)0 : ((vccrt_u128)1 << bits) - 1;
    vccrt_u128 signed_max = all_ones >> 1;
    vccrt_u128 magnitude;

    if (kind == 1)
        return 0;
    if (kind != 0 || integer_out_of_range(u, bits, is_signed))
        vccrt_raise(VCCRT_INVALID);
    else if (u->sticky || u->exponent < 0 ||
             (u->exponent < 127 && u->significand << (u->exponent + 1)))
        vccrt_raise(VCCRT_INEXACT);
    if (!is_signed && u->negative)
        return 0;
    if (kind != 0 || u->exponent >= bits)
        return !is_signed    ? all_ones
               : u->negative ? signed_max + 1
                             : signed_max;
    if (u->exponent < 0)
        return 0;
    magnitude = u->significand >> (127 - u->exponent);
    if (!is_signed)
        return magnitude;
    magnitude = u->negative ? (vccrt_u128)0 - magnitude : magnitude;
    return magnitude & all_ones;
}
