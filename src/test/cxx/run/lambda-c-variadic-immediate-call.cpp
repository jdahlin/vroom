/* cxx-run-flags: -std=c++20 */
/* [expr.prim.lambda.closure]/7: a closure with a C variadic parameter list
   is called at once (libstdc++'s std::visit: [](V &v, ...) -> V & {...}(v)),
   without any conversion to a function pointer. */
template <class V0, class... Vs>
V0 &first(V0 &a, Vs &...rest)
{
    V0 &v0 = [](V0 &v, ...) -> V0 & { return v; }(a, rest...);
    return v0;
}

int main()
{
    int a = 3, b = 4;
    return first(a, b) == 3 ? 0 : 1;
}
