// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim.id]/2 with [class.mfct.non.static]/2: an unqualified
// template-id of non-static member function templates is this->q<...>,
// which [expr.ref]/6.3.2 allows only before a call.
struct B {
  template <typename T> void q1(int); // expected-note {{possible target for call}}
  template <typename T> void q3(); // expected-note {{possible target for call}}
  template <typename T> static void s();
  void h() {
    q1<int>; // expected-error-re {{reference to non-static member function must be called{{$}}}}
    q3<int>; // expected-error {{reference to non-static member function must be called; did you mean to call it with no arguments?}}
    q3<int>();
    void (*p)() = s<int>;
  }
};
