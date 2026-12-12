// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.deduct.call]/6: an overload set containing a function template,
// passed to a call argument-dependent lookup resolves, is a non-deduced
// context; R deduced from nothing else fails (cwg352).
namespace A {
enum E {};
template <typename R, typename P> void foo(E, R (*)(P)); // expected-note {{candidate template ignored: couldn't infer template argument 'R'}}
}
template <typename T> void arg(T);
int arg(int);
void f(A::E e) {
  foo(e, &arg); // expected-error {{no matching function for call to 'foo'}}
}
namespace B {
enum E {};
template <typename R> R bar(E, R (*)(char));
}
int g(char);
int g(long);
void h(B::E e) {
  int i = bar(e, &g);
}
