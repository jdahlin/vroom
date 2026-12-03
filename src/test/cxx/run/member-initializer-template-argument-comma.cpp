/* cxx-run-flags: -std=c++17 */
/* [temp.names]/3: while a class's members are collected, an initializer is
   skipped to its ',' or ';', and a ',' inside the template-argument-list
   of a template-name is not the end of the member-declarator */
template <template <class> class Op, class A> struct detect {
    enum { value = 3 };
};
template <class P> struct holder {
    int f() { return v<P>; }
    template <class U> using same = U;
    template <class X> static constexpr int v = detect<same, X>::value;
};
int main()
{
    holder<int> h;
    return h.f() == 3 ? 0 : 1;
}
