/* cxx-run-flags: -std=c++17 */
// [temp.deduct.type]/8: a value-dependent noexcept-specifier takes no part
// in ordering function templates by their types: the explicit
// specialization below is f(T*)'s, the more specialized one.
template <typename T, typename U> int f(U) noexcept(noexcept(T())) { return 0; }
template <typename T> int f(T *) noexcept { return 1; }
template <> int f<int>(int *) noexcept { return 2; }

int main()
{
    int i = 0;
    short s = 0;
    if (f<int>(1) != 0)
        return 1;
    if (f<short>(&s) != 1)
        return 2;
    if (f<int>(&i) != 2)
        return 3;
    return 0;
}
