/* [expr.static.cast], [temp.dep.expr]/3: a cast to a reference to an array
   whose bound is a template's parameter, written in the cast
   (Boost.Compat's to_array) */
template <int N> int first(int (&a)[N])
{
    return static_cast<int (&)[N]>(a)[0];
}
template <class T, int N> T last(T (&&a)[N])
{
    return static_cast<T(&&)[N]>(a)[N - 1];
}
template <int N> constexpr int size(const int (&a)[N])
{
    return sizeof((const int(&)[N])a);
}

int main()
{
    int a[3] = {5, 6, 7};
    if (first(a) != 5)
        return 1;
    if (last({1L, 2L, 9L}) != 9)
        return 2;
    static constexpr int b[4] = {};
    static_assert(size(b) == 4 * sizeof(int));
    return size(a) != 3 * sizeof(int);
}
