// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.dtor]/12: the implicit virtual destructor's operator delete; before
// C++11 none usable is an error clang reports when it defines the
// destructor, at the first use that needs it, which it rejects too.
struct B { virtual ~B(); };
struct D : B { // expected-error {{no suitable member 'operator delete' in 'D'}}
  void operator delete(void *, int); // expected-note {{declared here}}
};
void f() { D d; } // expected-note {{implicit destructor for 'D' first required here}}
void g() { D d; }
