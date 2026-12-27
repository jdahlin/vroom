// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.variadic]/5: a pack expanded from an enclosing specialization's takes
// that many explicit arguments; the rest go to the parameters after it.
template<class... T> struct A {
 template<T... V> static constexpr int g() { return sizeof...(V); }
 template<T... V, int... Z> static constexpr int h() { return 10*sizeof...(V)+sizeof...(Z); }
};
static_assert(A<>::g<>() == 0, "");
static_assert(A<int>::g<1>() == 1, "");
static_assert(A<>::h<1>() == 1, "");
static_assert(A<>::h<1,2>() == 2, "");
static_assert(A<int>::h<1>() == 10, "");
static_assert(A<int>::h<1,2>() == 11, "");
static_assert(A<int,int>::h<1,2,3>() == 21, "");
template <class... T> struct B {
    template <T... X, int Y> static constexpr int g() { return Y; }
};
static_assert(B<>::g<1>() == 1, "");
static_assert(B<int>::g<1, 2>() == 2, "");
