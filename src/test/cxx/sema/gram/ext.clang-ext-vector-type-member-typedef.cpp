// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:clang_ext_vector_type] on a member typedef, of a class template
// too, and with a large count.
template <typename T> struct Vector {
  typedef T type __attribute__((ext_vector_type(4)));
};
Vector<int> int_vector;
typedef Vector<float>::type F4;
struct S {
  typedef int I4 __attribute__((ext_vector_type(4)));
  I4 v;
};
typedef char check[sizeof(S) == 16 ? 1 : -1];
template <unsigned long long N> struct Big {
  typedef bool __attribute__((ext_vector_type(N))) type;
};
typedef Big<8388608>::type Max;
