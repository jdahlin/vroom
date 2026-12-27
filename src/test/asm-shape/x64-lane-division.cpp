/* 16-bit lanes divided by a vector that inlining shows to be one constant: the high half of a
 * product.
 *
 * Why: skvx's `(x + 127) / 255` divides by a vector its constructor filled, an unknown vector where
 * the operator is defined, so Skia's 8-bit blits ran sixteen `div` instructions for every four
 * pixels.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: through_reference: pmulhuw
 * MATCH: through_reference: psrlw\s+\$7
 * NO-MATCH: through_reference: \bdiv
 * MATCH: filled: psrlw\s+\$1,
 * NO-MATCH: filled: \bdiv|paddw\s+\.LC
 * MATCH: by_eight: psrlw\s+\$3
 * NO-MATCH: by_eight: \bdiv|pmulhuw
 * MATCH: unknown: divl
 * NO-MATCH: unknown: pmulhuw
 */
using Words [[gnu::vector_size(16)]] = unsigned short;
using Long [[gnu::vector_size(32)]] = unsigned short;

inline void over(Long &out, const Long &x, const Long &y)
{
    out = x / y;
}
inline Words quotient(const Words &x, const Words &y)
{
    return x / y;
}
extern "C" {
void through_reference(Long *x)
{
    const Long by = Long{} + static_cast<unsigned short>(255);
    over(*x, *x, by);
}
Words filled(Words x)
{
    const Words by = Words{} + static_cast<unsigned short>(3);
    return quotient(x, by);
}
Words by_eight(Words x)
{
    const Words by = Words{} + static_cast<unsigned short>(8);
    return quotient(x, by);
}
Words unknown(Words x, Words y)
{
    return quotient(x, y);
}
}
