// [abi:expressions]: a static data member of a partial specialization, a
// concept's argument in a member template's requires-clause.
template <unsigned long X, unsigned long N> concept FromExtent = X == N;

template <class E, unsigned long N = 0, class P = E *> struct span;

template <class E, class P> struct span<E, 0, P> {
    static constexpr unsigned long extent = 0;
    template <class R>
        requires FromExtent<extent, 0>
    span(R &&) {}
};

struct A {};

// MANGLE: _ZN4spanIcLm0EPcEC2IR1AQ10FromExtentIL_ZNS_IT_Lm0ET0_E6extentEELi0EEEEOS5_
void f(A a) { span<char> s(a); }
