/* `!(a > b)` of two floats is the opposite condition of the same flags, not a test of the
 * comparison's value.  (It is not `a <= b`, which a NaN makes false: the simplifier leaves it.)
 * Where something writes the flags between, the value is tested.
 *
 * Why: SkPathPriv::IsRectContour's direction, `cross > 0 ? kCW : kCCW`.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: greater: setbe
 * NO-MATCH: greater: test|sete|seta
 * MATCH: greater_equal: setb\t
 * NO-MATCH: greater_equal: test|sete
 * MATCH: less: setbe
 * NO-MATCH: less: test|sete
 * MATCH: unordered: setnp
 * NO-MATCH: unordered: test|sete
 * MATCH: later: test
 */
int greater(float a, float b) { return !(a > b); }
int greater_equal(double a, double b) { return !(a >= b); }
int less(float a, float b) { return !(a < b); }
int unordered(float a, float b) { return !__builtin_isunordered(a, b); }
int later(float a, float b, unsigned *p)
{
    int c = a > b;
    *p += c;
    return !c;
}
