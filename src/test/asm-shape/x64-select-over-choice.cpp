/* A cmov is made over the one of its two values that dies there, with no copy in front of it.
 *
 * Why: in V8's elements.cc 1,000 of 1,500 cmovs had a copy before them, in clang's code 2 of 950.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * NO-MATCH: pick: \tmov[lq]\t%\w+, %\w+\n\tcmov
 * COUNT: pick: \tcmov: 1
 */
extern "C" void pick(long *to, long a, long b, long m)
{
    long x = m < 7 ? a : b;
    to[0] = x;
    to[1] = x + m;
}
