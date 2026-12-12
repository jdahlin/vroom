// RUN: %clang_cc1 -std=c++98 -pedantic -Wno-c11-extensions -fsyntax-only -verify %s
// [ext:clang_atomic] _Atomic on an anonymous union is ignored with a
// warning: its members are the class's or namespace's, plain objects.
struct S {
  _Atomic union { int n; }; // expected-warning {{anonymous union cannot be '_Atomic'}}
};
int g(S s) { return s.n; }
static _Atomic union { int q; }; // expected-warning {{anonymous union cannot be '_Atomic'}}
int h() { return q; }
