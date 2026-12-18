/* cxx-run-flags: -std=c++20 */
/* A lambda in a member alias template's type belongs to the class, not to the
   function that names the alias: S<int>::$_0, as clang mangles it. */
template <class T> struct S {
    template <class U> using type1 = decltype([] { return U{}; });
};

int main()
{
    using T1 = S<int>::type1<int>;
    return T1()();
}
