/* [ext:gnu_attributes], [impl.clang]: a visibility written only at the definition outside its class
   template is not a member function's instances', as it is a member template's, a static data
   member's and a member's that is no template's (NAME.symbols = clang's) */
template <class A> struct V {
    template <class U> int f(U);
    static int s;
    template <class U> struct N {
        int q();
    };
    __attribute__((visibility("hidden"))) int k();
};
template <class A>
template <class U>
__attribute__((visibility("hidden"))) int V<A>::f(U)
{
    return 1;
}
template <class A> __attribute__((visibility("hidden"))) int V<A>::s = 4;
template <class A> int V<A>::k()
{
    return 1;
}
template <class A>
template <class U>
__attribute__((visibility("hidden"))) int V<A>::N<U>::q()
{
    return 1;
}
struct P {
    template <class T> int h(T);
};
template <class T> __attribute__((visibility("hidden"))) int P::h(T)
{
    return 1;
}
int main()
{
    V<int> v;
    V<int>::N<int> n;
    P p;
    return v.f(1) + v.s + v.k() + n.q() + p.h(1) - 8;
}
