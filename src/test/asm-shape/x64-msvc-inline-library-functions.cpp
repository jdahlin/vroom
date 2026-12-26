/* [impl.clang] Microsoft's C library has ceill and floorl as inline functions of <math.h> only, so a builtin that is
 * not folded calls the double's function: a long double is a double there.  Others, as truncl, it exports.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: "?up@@YAOO@Z": (?:call|jmp)q?\tceil\n
 * MATCH: "?down@@YAOO@Z": (?:call|jmp)q?\tfloor\n
 * MATCH: "?cut@@YAOO@Z": (?:call|jmp)q?\ttruncl\n
 */
long double up(long double x)
{
    return __builtin_ceill(x);
}
long double down(long double x)
{
    return __builtin_floorl(x);
}
long double cut(long double x)
{
    return __builtin_truncl(x);
}
