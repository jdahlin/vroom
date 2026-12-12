// RUN: %clang_cc1 -std=c++98 -fms-extensions -fsyntax-only -verify %s
// [ext:microsoft_declspec] in Microsoft mode a member declaration
// qualified by its own class is accepted with a warning, as if
// unqualified: the members are the class's.
struct D {
  int v;
  D::D() : v(3) {} // expected-warning {{extra qualification on member 'D'}}
  int D::get() { return v; } // expected-warning {{extra qualification on member 'get'}}
  static int D::s; // expected-warning {{extra qualification on member 's'}}
};
int D::s = 4;
int use() { D d; return d.get() + D::s; }
