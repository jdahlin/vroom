/* [abi:expressions]: "sP <template-arg>* E", sizeof... of an alias template's
   pack that the enclosing template's own packs gave the elements of */
template <int... T> using N = int[sizeof...(T)];
template <class... T> using W = int[sizeof...(T)];
template <int... A> void f(N<A...> &) {}
template <int... A> void h(N<(A + 1)...> &) {}
template <int... A> void k(N<0, A...> &) {}
template <int... A> void m(N<A..., 0> &) {}
template <class A, class... B> void w(W<A, B..., int> &, B...) {}
/* (its own pack: sZ) */
template <class... T> void own(int (&)[sizeof...(T)], T...) {}
struct S {
    template <class... A, class B, class... C>
    void f(W<A..., B, C...> &, B, C...)
    {
    }
};
void use(S s)
{
    int three[3];
    int four[4];
    int six[6];
    f<1, 2, 3>(three);
    h<1, 2, 3>(three);
    k<1, 2, 3>(four);
    m<1, 2, 3>(four);
    w<char, int, int>(four, 1, 2);
    own(three, 1, 2, 3);
    s.f<int, int>(six, 1, 2, 3, 4);
}
// MANGLE: _Z1fIJLi1ELi2ELi3EEEvRAsPXspT_EE_i
// MANGLE: _Z1hIJLi1ELi2ELi3EEEvRAsPXspplT_Li1EEE_i
// MANGLE: _Z1kIJLi1ELi2ELi3EEEvRAsPLi0EXspT_EE_i
// MANGLE: _Z1mIJLi1ELi2ELi3EEEvRAsPXspT_ELi0EE_i
// MANGLE: _Z1wIcJiiEEvRAsPT_DpT0_iE_iS2_
// MANGLE: _Z3ownIJiiiEEvRAsZT__iDpT_
// MANGLE: _Z3use1S
// MANGLE: _ZN1S1fIJiiEiJiiiEEEvRAsPDpT_T0_DpT1_E_iS3_S5_
