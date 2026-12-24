/* A float compared for equality: the low bit of cmpss's mask where it is a value, the flags where a
 * branch or a select reads it.
 *
 * Why: equal is ZF set and PF not, so the value took sete, setnp, and, movzbl after ucomiss, and a
 * select tested that value again.  Skia's SkPathPriv::IsRectContour compares every side of a path with
 * zero and combines the answers; clang makes them with cmpeqss.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * WITH: _Z5equalff: cmpss
 * WITHOUT: _Z5equalff: ucomiss|setn?p|sete
 * MATCH: _Z5equalff: cmpss	\$0
 * MATCH: _Z7unequaldd: cmpsd	\$4
 * WITHOUT: _Z7unequaldd: ucomisd|setn?p
 * WITHOUT: _Z4bothffff: ucomiss|setn?p
 * WITH: _Z6chosenfll: cmovne
 * WITH: _Z6chosenfll: cmovp
 * WITHOUT: _Z6chosenfll: set[a-z]+|test
 * WITH: _Z8branchedfPi: jp
 * WITHOUT: _Z8branchedfPi: cmpss|set[a-z]+
 * WITHOUT: _Z7orderedff: cmpss
 */
bool equal(float a, float b) { return a == b; }
bool unequal(double a, double b) { return a != b; }
bool both(float a, float b, float c, float d) { return (a == 0) ^ (b == 0) ^ (c != d); }
long chosen(float a, long x, long y) { return a == 0 ? x : y; }
int call();
int branched(float a, int *p) { if (a == 0) return call(); return *p; }
bool ordered(float a, float b) { return a < b; }
