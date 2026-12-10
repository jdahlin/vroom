/* [impl.clang] "Tk": a type-constraint naming a concept of a namespace,
   with arguments after the parameter (vcc's flags.h) */
namespace n {
template <class A, class B> concept same = __is_same(A, B);
namespace m {
template <class A, class B> concept in = true;
}
} // namespace n
struct H { };
enum class E { a };
template <class T> struct S {
    template <n::same<T>... R> S(T, R...) {}
    template <n::m::in<T> R, n::m::in<T> Q> void c(R, Q) {}
    template <n::same<T> R> void e(R) {}
};
void f()
{
    S<E> s(E::a, E::a);
    S<H> h(H{});
    h.c(H{}, 2);
    s.e(E::a);
}
// MANGLE: _ZN1SI1EE1eITkN1n4sameIT_EES0_EEvS5_
// MANGLE: _ZN1SI1EEC2ITpTkN1n4sameIT_EEJS0_EEES0_DpT_
// MANGLE: _ZN1SI1HE1cITkN1n1m2inIT_EES0_TkNS5_IS6_EEiEEvS6_T0_
// MANGLE: _ZN1SI1HEC2ITpTkN1n4sameIT_EEJEEES0_DpT_
