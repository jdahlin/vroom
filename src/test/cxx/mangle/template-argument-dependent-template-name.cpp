/* [abi:mangle.template-arg], [abi:mangling-compression]: a dependent
   template-name as a template template argument, T::template TT, as clang
   writes it: sr, the qualifier (T_, or N T_ 1A E), the name; the whole a
   candidate after the qualifier's */
template <template <class T> class> struct Z {};
template <class T> int h(Z<T::template TT> *, Z<T::template TT> *)
{
    return 7;
}
template <class T> int k(Z<T::template TT> *, T)
{
    return 7;
}
template <class T> int m(Z<T::A::template TT> *)
{
    return 7;
}
struct E {
    template <class U> struct TT {};
    struct A {
        template <class U> struct TT {};
    };
};
int use()
{
    return h<E>(0, 0) + k<E>(0, E()) + m<E>(0);
}
// MANGLE: _Z1hI1EEiP1ZIsrT_2TTES5_
// MANGLE: _Z1kI1EEiP1ZIsrT_2TTES2_
// MANGLE: _Z1mI1EEiP1ZIsrNT_1AE2TTE
