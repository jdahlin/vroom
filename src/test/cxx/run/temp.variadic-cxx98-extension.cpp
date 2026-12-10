/* cxx-run-flags: -std=c++98 */
// [ext:clang_later_edition_features] variadic templates and lambdas before
// C++11, which clang accepts with -Wc++11-extensions.
template <typename... T>
int count(T... t)
{
    return sizeof...(T);
}

template <typename T>
T sum(T t)
{
    return t;
}
template <typename T, typename... Rest>
T sum(T t, Rest... rest)
{
    return t + sum(rest...);
}

int main()
{
    if (count(1, 2.0, 'c') != 3)
        return 1;
    if (sum(1, 2, 3, 4) != 10)
        return 2;
    int base = 5;
    int r = [&](int x) { return x + base; }(2);
    if (r != 7)
        return 3;
    return 0;
}
