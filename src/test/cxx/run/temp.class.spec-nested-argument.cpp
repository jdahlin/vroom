/* [temp.class.spec]/8.2 is about the partial specialization's own
   arguments: false is It's argument, and It's defaulted parameter of type
   typename C::st is no specialized argument (libc++'s
   __specialized_algorithm<_Algorithm::__fill_n,
   __single_iterator<__bit_iterator<_Cp, false> > >) */
template <class C, bool B, typename C::st = 0> struct It { };
template <class> struct S { };
template <class A, class... R> struct Alg {
    static const int value = 0;
};
struct K {
    struct f { };
};
template <class C> struct Alg<K::f, S<It<C, false> > > {
    static const int value = 1;
};
struct W {
    typedef int st;
};
int main()
{
    if (Alg<K::f, S<It<W, false> > >::value != 1)
        return 1;
    if (Alg<K::f, S<It<W, true> > >::value != 0)
        return 2;
    return 0;
}
