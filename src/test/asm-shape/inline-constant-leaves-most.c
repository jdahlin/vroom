/* A constant argument that decides a branch of the callee, and leaves most of its code, is no reason to copy it.
 *
 * keep, never: the call stays at -O2, as with clang.  (-O3 inlines it, as the call is most of what `one` does:
 * inline-speedup.c.)
 *
 * TARGET: x86_64-linux-gnu aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: one: mixed
 * MATCH: other: mixed
 * NO-MATCH: none: mixed
 */
static unsigned long mixed(unsigned long x, int mode)
{
    if (!mode)
        return x + 5;
    x = (x * 33) ^ (x >> 3) ^ 91;
    x = (x * 33) ^ (x >> 3) ^ 92;
    x = (x * 33) ^ (x >> 3) ^ 93;
    x = (x * 33) ^ (x >> 3) ^ 94;
    x = (x * 33) ^ (x >> 3) ^ 95;
    x = (x * 33) ^ (x >> 3) ^ 96;
    x = (x * 33) ^ (x >> 3) ^ 97;
    x = (x * 33) ^ (x >> 3) ^ 98;
    x = (x * 33) ^ (x >> 3) ^ 99;
    x = (x * 33) ^ (x >> 3) ^ 100;
    x = (x * 33) ^ (x >> 3) ^ 101;
    x = (x * 33) ^ (x >> 3) ^ 102;
    x = (x * 33) ^ (x >> 3) ^ 103;
    x = (x * 33) ^ (x >> 3) ^ 104;
    x = (x * 33) ^ (x >> 3) ^ 105;
    x = (x * 33) ^ (x >> 3) ^ 106;
    x = (x * 33) ^ (x >> 3) ^ 107;
    x = (x * 33) ^ (x >> 3) ^ 108;
    x = (x * 33) ^ (x >> 3) ^ 109;
    x = (x * 33) ^ (x >> 3) ^ 110;
    x = (x * 33) ^ (x >> 3) ^ 111;
    x = (x * 33) ^ (x >> 3) ^ 112;
    x = (x * 33) ^ (x >> 3) ^ 113;
    x = (x * 33) ^ (x >> 3) ^ 114;
    return x;
}
unsigned long none(unsigned long x)
{
    return mixed(x, 0);
}
unsigned long one(unsigned long x)
{
    return mixed(x, 1);
}
unsigned long other(unsigned long x, int mode)
{
    return mixed(x, mode);
}
