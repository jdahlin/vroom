// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [namespace.udecl]/11 (CWG 1, open): a call through a using-declaration
// sees the default arguments of the declarations before it; clang does not
// see those a later redeclaration adds.
namespace X { int f(int n); } // expected-note {{candidate function not viable: requires single argument 'n', but no arguments were provided}}
using X::f;
namespace X { int f(int n = 0); int f(int, int); }
int a = f(); // expected-error {{no matching function for call to 'f'}}
int b = f(1);
int c = X::f();
namespace A { void f2(int); } // expected-note {{candidate function not viable: requires 1 argument, but 0 were provided}}
namespace B { using A::f2; }
namespace A { void f2(int = 3); }
void g2() { using B::f2; f2(); } // expected-error {{no matching function for call to 'f2'}}
void g3() { using A::f2; f2(); }
void g4() { A::f2(); }
