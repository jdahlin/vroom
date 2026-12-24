/* cxx-run-requires: cpu=x86_64, os!=windows */
/* cxx-run-flags: -frounding-math */
// -frounding-math: a quotient before a change of the rounding mode is not the one behind it, though both
// have the same operands, in one block, in a branch and in a loop.  (By default they are one value, in
// clang as in vcc.)
extern "C" int fesetround(int);
extern "C" int printf(const char *, ...);
enum { FE_DOWNWARD = 0x400, FE_UPWARD = 0x800 };

__attribute__((noinline)) bool block(double a, double b)
{
    fesetround(FE_UPWARD);
    double up = a / b;
    fesetround(FE_DOWNWARD);
    double down = a / b;
    fesetround(0);
    return up > down;
}
__attribute__((noinline)) bool branch(double a, double b, bool change)
{
    double first = a / b;
    if (change)
        fesetround(FE_UPWARD);
    double second = a / b;
    fesetround(0);
    return first != second;
}
__attribute__((noinline)) int loop(float a, float b)
{
    static const int modes[4] = {0, FE_UPWARD, FE_DOWNWARD, FE_UPWARD};
    int changed = 0;
    float before = a * b;
    for (int m : modes) {
        fesetround(m);
        float now = a * b;
        changed += now != before;
        before = now;
    }
    fesetround(0);
    return changed;
}
int main()
{
    printf("%d %d %d %d\n", block(1, 3), branch(2, 3, true), branch(2, 3, false), loop(1.1f, 1.3f));
}
