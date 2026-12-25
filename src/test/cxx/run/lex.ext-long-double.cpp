/* cxx-run-flags: -std=c++20 -fsema2 */
// [lex.ext]/4: a user-defined-floating-point-literal is its operator's long
// double argument, also when no double holds the value
struct Seconds {
    double value;
};
constexpr Seconds operator""_s(long double v) { return {static_cast<double>(v)}; }
constexpr long double operator""_twice(long double v) { return 2 * v; }
constexpr long double operator""_same(long double v) { return v; }
constexpr Seconds duration = 0.12_s;
constexpr long double doubled = 0.1_twice;
static_assert(doubled == 0.2L, "");
static_assert(0.1_same == 0.1L, "");
// (where long double has the format of double, they are equal)
static_assert((0.1_same != 0.1) == (sizeof(long double) > sizeof(double)), "");

int main()
{
    long double at_run_time = 1'0.3_same;
    return duration.value != 0.12 || (0.7_s).value != 0.7 ||
           at_run_time != 10.3L || 0.1_twice != 0.2L || 0x1.8p1_same != 3.0L;
}
