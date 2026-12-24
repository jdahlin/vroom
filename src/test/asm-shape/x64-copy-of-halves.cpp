/* A copy of 16 bytes just written as two halves goes by halves: a load is served from the store
 * buffer only when one store wrote all of it, and a movups there waits a dozen cycles.  The
 * 128-bit product of Skia's wyhash at -O0 made four such copies: 3.7 times clang's cycles.  What
 * was written at once, in smaller pieces, or elsewhere is still copied at once
 * (arch/x64/vir/folds.cpp, x64_vir_copies_words).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: product: movups
 * NO-TEXT: pair: movups
 * NO-TEXT: copy_of_copy: movups
 * TEXT: elsewhere: movups
 * TEXT: smaller: movups
 */
struct Pair { long first, second; };
struct Four { int a, b, c, d; };
extern "C" {
unsigned long product(unsigned long a, unsigned long b)
{
    __uint128_t r = a;
    r *= b;
    return (unsigned long)r ^ (unsigned long)(r >> 64);
}
long pair(long x, long y)
{
    Pair p;
    p.first = x;
    p.second = y;
    Pair q = p;
    return q.second;
}
long copy_of_copy(long x, long y)
{
    Pair p;
    p.first = x;
    p.second = y;
    Pair q = p;
    Pair r = q;
    return r.second;
}
long elsewhere(Pair *from)
{
    Pair q = *from;
    return q.second;
}
int smaller(int x)
{
    Four p;
    p.a = x, p.b = x, p.c = x, p.d = x;
    Four q = p;
    return q.d;
}
}
