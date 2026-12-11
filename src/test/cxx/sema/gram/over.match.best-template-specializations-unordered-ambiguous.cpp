// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.best]/2, [temp.func.order]/6: g<float>(float) and
// g<float>(float&) convert x alike and neither template is more
// specialized: the call is ambiguous.
template <class T> void g(T);  // expected-note {{candidate}}
template <class T> void g(T&); // expected-note {{candidate}}
void m() {
  float x;
  g(x); // expected-error {{ambiguous}}
}
