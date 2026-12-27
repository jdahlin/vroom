// [abi:expressions], [impl.clang]: a concept-id's argument for a non-type
// parameter is encoded as it was written, not converted to the parameter's
// type: Li1E for the 1 of TN<T, 1>, L_ZL1kE for a constant k.
constexpr unsigned long k = 3;
template <class T, unsigned long N> concept TN = sizeof(T) >= N;
template <class T, bool B, auto... V> concept TB = B;
enum E { x };
template <class T, E e> concept TE = true;
template <class T, char c = 'a'> concept TD = true;
template <class R> requires TB<R, true, 1, 2> void a(R) {}
template <class R> requires TE<R, x> void b(R) {}
template <class R> requires TD<R> void c(R) {}
template <class R> requires (TN<R, 1> && !TN<R, 100>) void d(R) {}
template <class R> requires requires(R r) { { r } -> TN<1>; } void e(R) {}
template <class R> TN<1> auto f(R r) { return r; }
template <class R, class S> requires TN<R, 1 + 1> || TN<S, sizeof(int)> void g(R, S) {}
void h(TN<2> auto) {}
template <class R> requires TN<R, k> void i(R) {}
template <class T> struct P {
    template <TN<1> R> void m(R) {}
    template <class R> requires TN<R, sizeof(T)> void n(R) {}
    template <class R> requires TN<T, 1> void o(R) {}
    friend void fr(P, TN<1> auto) {}
};
void use()
{
    a(1), b(1), c(1), d(1), e(1), f(1), g(1, 2), h(1), i(1);
    P<int> p;
    p.m(1), p.n(1), p.o(1), fr(p, 1);
}
// MANGLE: _Z1aIiQ2TBIT_Lb1ELi1ELi2EEEvS0_
// MANGLE: _Z1bIiQ2TEIT_L1E0EEEvS0_
// MANGLE: _Z1cIiQ2TDIT_EEvS0_
// MANGLE: _Z1dIiQaa2TNIT_Li1EEnt2TNIS0_Li100EEEvS0_
// MANGLE: _Z1eIiQrQT__XfL0p_R2TNILi1EEEEvS0_
// MANGLE: _Z1fIiEDk2TNILi1EET_
// MANGLE: _Z1gIiiQoo2TNIT_XplLi1ELi1EEE2TNIT0_Lm4EEEvS0_S1_
// MANGLE: _Z1hITk2TNILi2EEiEvT_
// MANGLE: _Z1iIiQ2TNIT_L_ZL1kEEEvS0_
// MANGLE: _Z2frITk2TNILi1EEiEv1PIiET_
// MANGLE: _ZN1PIiE1mITk2TNILi1EEiEEvT_
// MANGLE: _ZN1PIiE1nIiQ2TNITL0__XstT_EEEEvS3_
// MANGLE: _ZN1PIiE1oIiQ2TNIT_Li1EEEEvS2_
