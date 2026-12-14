/* cxx-run-xfail: x86-64 -O0 symbols differ from clang's (TODO.md: C++ x86-64 -O0 symbol attributes) */
/* cxx-run-xfail-levels: 0 */
// [impl.clang] the closure type of a namespace-scope inline variable's
// initializer as a template argument: its data-member-prefix makes it a
// <nested-name>, N 6bottom M UlvE_ E, and a substitution candidate after.
inline auto bottom = [] { return 1; };
inline auto top = [](int x) { return x; };
template <class T> struct Wrap {
    static int f() { return 2; }
};
template <class T, class U> struct Pair {
    static int g() { return 3; }
};
template <class T> int call(T t) { return t(); }

int main()
{
    return Wrap<decltype(bottom)>::f() +
           Pair<decltype(bottom), decltype(bottom)>::g() +
           Pair<decltype(top), decltype(bottom)>::g() + call(bottom) - 9;
}
