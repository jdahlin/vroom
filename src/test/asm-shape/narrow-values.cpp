/* An operation on a narrow type is one on int without extensions, where only its low bytes are read.
 *
 * Why: C++ promotes both operands and converts the result back, so Skia's srcover_p (a byte from two
 * bytes, called per pixel by the blur) had five extensions.  A store and a return read the low bytes
 * alone, and x86-64's callers extend what they pass; clang has none of these either.  `whole` and
 * `quotient` read every byte and keep theirs.  `forward` returns a byte as it got it: a jump.
 *
 * TARGET: x86_64-linux-gnu
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * WITHOUT: _Z3sumhh: movz|uxtb|ubfx|and
 * WITHOUT: _Z4overhh: movzbl|movzbq|uxtb
 * WITHOUT: _Z3putPhii: movz|uxtb|ubfx
 * WITHOUT: _Z7forwardh: callq?|bl
 * WITH: _Z5wholei: movzbl|and|uxtb|ubfx
 * WITH: _Z8quotienti: movzbl|and|uxtb|ubfx
 */
using u8 = unsigned char;
u8 g(u8);
u8 sum(u8 a, u8 b) { return a + b; }
u8 over(u8 s, u8 d) { unsigned p = (255 - s) * d + 128; return s + (p * 257 >> 16); }
void put(u8 *p, int x, int y) { *p = x ^ y; }
int whole(int x) { return g(x); }
u8 forward(u8 x) { return g(x); }
unsigned quotient(int x) { return u8(x) / 7u; }
