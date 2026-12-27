/* cxx-run-flags: -std=c++20 */
// [expr.const]/13: a call of an immediate function in a default argument is
// evaluated where a call in a lambda uses that argument.
template <class T> consteval T low() { return T(-5); }
template <class T> T clamp(int v, T least = low<T>())
{
    if (v < least)
        return least;
    return T(v);
}
consteval int seven() { return 7; }
int plain(int v = seven()) { return v; }

int main()
{
    auto l = [](int v) { return clamp<signed char>(v); };
    auto g = [&](auto v) { return clamp<decltype(v)>(v) + plain(); };
    return l(-100) != -5 || l(3) != 3 || g(-9) != 2;
}
