// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [class.copy.ctor]/5: a constructor template is never instantiated to
// take its own class by value; vcc recursed without end on it.
struct X2 {
  X2(); // expected-note {{candidate constructor not viable}}
  X2(X2 &); // expected-note {{candidate constructor not viable}}
  template <typename T> X2(T); // expected-note {{candidate template ignored: instantiation would take its own class type by value}}
};
void f(X2 x2) {
  X2 y = static_cast<X2 &&>(x2); // expected-error {{no matching constructor for initialization of 'X2'}}
  X2 z = 1;
}
