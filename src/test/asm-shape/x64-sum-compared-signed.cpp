/* A sum or difference that cannot overflow, compared with 0 by <= or >: the flags of the
 * instruction itself answer, no test (arch/x64/vir/folds.cpp: x64_vir_flags_are_of_result).
 *
 * Why: `width -= count; if (width <= 0)` ends nearly every loop of Skia's blitters.  An unsigned
 * difference wraps and keeps its test, as does the low half of a longer sum.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * NO-MATCH: difference: test[lq]
 * NO-MATCH: stepped: test[lq]
 * MATCH: wrapped: testl
 * MATCH: low_half: testl
 */
extern "C" void more(int);
extern "C" void difference(int x, int y)
{
    x -= y;
    if (x > 0)
        more(x);
}
extern "C" void stepped(int x)
{
    x -= 3;
    if (x <= 0)
        more(x);
}
extern "C" void wrapped(unsigned x, unsigned y)
{
    x -= y;
    if (static_cast<int>(x) > 0)
        more(static_cast<int>(x));
}
extern "C" void low_half(long x, long y)
{
    x -= y;
    if (static_cast<int>(x) > 0)
        more(static_cast<int>(x));
}
