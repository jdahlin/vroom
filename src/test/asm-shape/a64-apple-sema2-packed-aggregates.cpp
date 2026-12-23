/* sema2, Apple's arm64: homogeneous aggregates that no vector register is
 * left for take their own size on the stack, each behind the one before, as
 * scalars do (the frame's two words are below them: x29 + 16 is the first).
 *
 * Why: each took whole words, so the second was read four bytes too far.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _single: ldr\ts[0-9]+, \[x29, #20\]
 * MATCH: _three: ldr\ts[0-9]+, \[x29, #28\]
 */
struct One {
    float a;
};
struct Three {
    float a, b, c;
};
#define REGISTERS                                                              \
    double, double, double, double, double, double, double, double
extern "C" {
float single(REGISTERS, One, One b)
{
    return b.a;
}
float three(REGISTERS, Three, One b)
{
    return b.a;
}
}
