/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.type]/4: decltype of a variable whose class is deduced at instantiation is dependent, one of an array is of its type */
template <class... T> struct Overloaded : T... {
    using T::operator()...;
};
template <class... T> Overloaded(T...) -> Overloaded<T...>;
template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
template <class... H> int visit(H... h)
{
    const Overloaded o{h...};
    decltype(o) &r = o;
    static_assert(same<decltype(o) &, const Overloaded<H...> &>);
    return r(3) + r("");
}
template <class T> int array(T t)
{
    int a[3] = {1, 2, 3};
    decltype(a) b = {4, 5, 6};
    return a[0] + b[2] + t;
}
int main()
{
    return !(visit([](int i) { return i; }, [](const char *) { return 9; }) ==
                 12 &&
             array(1) == 8);
}
