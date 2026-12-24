/* -O0, sema2: each operand of a condition's && is branched on, with no bool stored and read back,
 * and the difference of two pointers is one arithmetic shift ([expr.add]/5: the bytes are a
 * multiple of the size), as clang's.
 *
 * Why: llvm-test-suite's Shootout-C++ heapsort and moments, whose inner loops these are, as
 * x64-o0-cxx-logical-condition.cpp and x64-o0-pointer-difference.cpp have it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -std=c++20 -fsema2
 * NO-TEXT: both: \tset
 * NO-TEXT: both: \tmovb\t
 * NO-TEXT: looped: \tset
 * TEXT: count: \tsarq\t\$3, %r
 * NO-TEXT: count: \tshrq\t
 */
extern "C" {
int both(int j, int ir, double *ra)
{
    if (j < ir && ra[j] < ra[j + 1])
        j++;
    return j;
}
int looped(int j, int n)
{
    while (j < n || j < 3)
        j += 2;
    return j;
}
long count(double *b, double *e) { return e - b; }
}
