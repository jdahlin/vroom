// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [impl.clang] cwg386: a qualified friend whose name the namespace has
// only by a using-declaration is not befriended ("cannot befriend target
// of using declaration"), though [dcl.meaning]/2.2 would allow it.
namespace N1 {
void f(); // expected-note {{target of using declaration}}
}
namespace N2 {
using N1::f; // expected-note {{using declaration}}
class A {
  friend void N2::f(); // expected-error {{cannot befriend target of using declaration}}
};
void g();
class B {
  friend void N2::g();
};
}
