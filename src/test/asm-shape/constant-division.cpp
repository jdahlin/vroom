/* A division by a constant is a product, and the difference of two pointers an exact one.
 *
 * Why: C++ reached the divide instruction for every `/ 10` and every std::vector::size(); Skia's
 * SkRTree::insert had 17 of them in a row, most for quotients that were multiplied right back.
 *
 * TARGET: x86_64-linux-gnu
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * WITHOUT: _Z4distP1BS0_: idivq?|divq?|cqto|sdiv|udiv|mulq|smulh
 * WITHOUT: _Z5bytesP1BS0_: idivq?|cqto|sdiv|imulq|mul|madd|sarq|asr
 * WITHOUT: _Z4moreP1BS0_S0_: idivq?|cqto|sdiv|imulq|mul|madd
 * WITHOUT: _Z6digitsj: divl|idivl|divq|udiv
 * WITHOUT: _Z4signl: idivq|sdiv
 * WITHOUT: _Z6unusedl: idivq|sdiv|imulq|smulh
 */
struct B { int a[6]; };
long dist(B *a, B *b) { return b - a; }
long bytes(B *a, B *b) { return (b - a) * sizeof(B); }
bool more(B *a, B *b, B *c) { return (unsigned long)(b - a) < (unsigned long)(c - a); }
int digits(unsigned x) { int n = 0; do n++; while (x /= 10); return n; }
long sign(long x) { return x % 60; }
long unused(long x) { long y = x / 7; (void)y; return x; }
