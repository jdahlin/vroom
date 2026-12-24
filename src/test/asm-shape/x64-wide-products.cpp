/* Both halves of a 128-bit product: one mul, not an imul and a mul, and no copy of its factor.
 *
 * Why: every step of wyhash is `r = a * b; r.low ^ r.high` (Skia's compute_wyhash_*, 1.4 times
 * clang's cycles).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * WITHOUT: mix: imulq
 * NO-OPERAND: mix: r11
 * WITH: mix: mulq
 * WITH: low: imulq
 */
using U128 = unsigned __int128;
extern "C" {
unsigned long mix(unsigned long a, unsigned long b)
{
    const U128 r = U128{a} * b;
    return static_cast<unsigned long>(r) ^ static_cast<unsigned long>(r >> 64);
}
unsigned long low(unsigned long a, unsigned long b) { return static_cast<unsigned long>(U128{a} * b); }
}
