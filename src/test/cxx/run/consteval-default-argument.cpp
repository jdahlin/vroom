/* cxx-run-flags: -std=c++20 */
/* [expr.const]/13 with [dcl.fct.default]/9: an immediate invocation in a
   default argument, its value the same for every call (WebKit's
   clampToAccepting64) */
template <class T> consteval T lowest() { return static_cast<T>(-1); }
template <> consteval double lowest<double>() { return -2.5; }

template <class T> constexpr T clamp(double value, T low = lowest<T>())
{
    if (value < static_cast<double>(low))
        return low;
    return static_cast<T>(value);
}

struct Seconds {
    double value;
    template <class T> T as() const { return clamp<T>(value); }
};

consteval int three() { return 3; }
int plain(int a, int b = three() + three()) { return a + b; }

/* one no call uses may be of no constant value */
int variable = 7;
consteval int identity(int x) { return x; }
template <class T> int unused(T a, int b = identity(T::value)) { return 1; }

struct Value {
    static constexpr int value = 4;
};

int main()
{
    Seconds s{-9.0};
    if (s.as<int>() != -1 || s.as<long>() != -1 || s.as<double>() != -2.5)
        return 1;
    if (plain(1) != 7 || plain(1, 1) != 2)
        return 2;
    if (unused(Value{}) != 1 || unused(1, 2) != 1)
        return 3;
    return 0;
}
