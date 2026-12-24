/* sqrt, fmin, fmax and fabs of the C library are computed in place, also from C++.
 *
 * Why: they were calls through the PLT (__sqrtf, __fmaxf and __fminf were 4% of Skia's benchmarks),
 * and every register a loop holds is saved around a call.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: root: sqrtss
 * MATCH: root: sqrtf@PLT
 * MATCH: root_builtin: sqrtsd
 * MATCH: larger: maxss
 * NO-MATCH: larger: call|@PLT
 * MATCH: smaller: minsd
 * NO-MATCH: smaller: call|@PLT
 * NO-MATCH: magnitude: call|@PLT
 *
 * One that the program declares is its own.
 * MATCH: own: _ZN4math5fmaxfEff
 */
extern "C" {
float sqrtf(float) noexcept;
float fmaxf(float, float) noexcept;
double fmin(double, double) noexcept;
float fabsf(float) noexcept;
}
namespace math
{
float fmaxf(float, float);
}
extern "C" {
float root(float x)
{
    return sqrtf(x);
}
double root_builtin(double x)
{
    return __builtin_sqrt(x);
}
float larger(float x, float y)
{
    return fmaxf(x, y);
}
double smaller(double x, double y)
{
    return fmin(x, y);
}
float magnitude(float x)
{
    return fabsf(x);
}
float own(float x, float y)
{
    return math::fmaxf(x, y);
}
}
