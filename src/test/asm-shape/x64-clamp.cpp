/* A clamp has no branch: the inner choice, once it is a select, is the arm of the outer one
 * (vir/pass/if-conversion.cpp), and a 32-bit cmov leaves nothing for a zero extension to clear
 * (arch/x64/vir/folds.cpp: vir_upper_half_is_clear).
 *
 * Why: Skia adds fixed-point numbers with a sum that stops at both ends of the range, for each edge
 * and scan line; clang makes two cmovs of it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * FLAGS: -std=c++20
 * NO-MATCH: clamped: \tj[a-z]+
 * MATCH: extended: \tcmov[a-z]+
 * NO-MATCH: extended: movl\t%eax, %eax
 */
extern "C" void clamped(long x, int *to)
{
    int y = static_cast<int>(x);
    if (x < -100)
        y = -100;
    else if (x > 100)
        y = 100;
    *to = y;
}
extern "C" unsigned long extended(int x, int y)
{
    int z = x + 1;
    if (x < y)
        z = y ^ 1;
    return static_cast<unsigned>(z);
}
