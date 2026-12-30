/* [temp.param]/18: a template parameter pack that is a pack expansion has as
   many parameters as the packs around it, and need not be the last */
// std: c++20
template <class... T> struct Values {
    template <T... t, class U> struct B {
        static const int n = sizeof(U);
    };
};
template <class... Ts> struct A {
    template <template <class, Ts = 0> class... Cs, Cs<Ts>... Vs> struct B {};
};
template <class... T> struct C {
    template <template <T> class... TP, class U> struct D {
        static const int n = sizeof(U);
    };
};
template <int> struct X;
int main()
{
    if (Values<int, char>::B<1, 2, short>::n != 2)
        return 1;
    return C<int, int>::D<X, X, int>::n != 4;
}
