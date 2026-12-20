/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: float and double: literals, [conv.fpprom], [conv.fpconv],
   [conv.fpint], [conv.bool], the usual arithmetic conversions, the
   operators, constants folded and objects of static storage duration */
double half(double x) { return x / 2; }
float twice(float x) { return x * 2; }
int truncated(double x) { return x; }
double widened(int x) { return x; }
double global = 2.5;
float small = 0.1f;
constexpr double k = 1.5 * 4 - 1;
int differs(double got, double want) { return got != want; }
int main()
{
    double d = half(7);
    float f = twice(1.25f);
    bool nonzero = d;
    int r = differs(d, 3.5) + differs(f, 2.5) + differs(truncated(-2.75), -2) +
            differs(widened(3) + global, 5.5) + differs(small, 0.1f) +
            differs(k, 5) + differs(-d, -3.5) + !nonzero +
            differs(d < f, 0) + differs(1e300 * 1e10 > 0, 1) +
            differs(truncated(f + 0.5), 3);
    return r;
}
