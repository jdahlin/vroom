// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.dtor]/14, [class.temporary]/4: the temporary a conversion
// function returns by value is destroyed at the end of the
// full-expression; its destructor is potentially invoked and shall be
// accessible (here in a friend).
class X {
  ~X(); // expected-note {{declared private here}}
  friend void h();
};
struct Y1 {
  operator X();
};
void g() {
  const X &xr = Y1(); // expected-error {{temporary of type 'X' has private destructor}}
}
void h() {
  const X &xr = Y1();
}
