// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [expr.prim.id]/2 with [class.mfct.non.static]/2: the unqualified name of
// non-static member function templates alone is this->q, which
// [expr.ref]/6.3.2 allows only before a call.
struct B {
  template <typename T1> void q6(); // expected-note {{possible target for call}}
  void k() { q6; } // expected-error-re {{reference to non-static member function must be called{{$}}}}
  void l() { q6<int>(); }
};
