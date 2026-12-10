/* diag-flags: -std=c++98 -pedantic-errors */
// [ext:clang_later_edition_features] variadic templates, lambdas and default
// member initializers before C++11: clang's -Wc++11-extensions, an error
// under -pedantic-errors.
template <typename... T>
int count(T... t)
{
    return sizeof...(T);
}
int one = [](int x) { return x; }(1);
struct S {
    int m = 1;
};
