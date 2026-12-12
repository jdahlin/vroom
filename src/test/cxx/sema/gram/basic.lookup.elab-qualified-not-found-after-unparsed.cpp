// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [basic.lookup.elab], [namespace.memdef]/2: the declaration of the global
// scope that is not parsed (vcc keeps X::X()'s tokens) may spell X, but it
// declares no member of N::N, so N::X is not found there.
X::X() : a(5) {} // expected-error {{use of undeclared identifier 'X'}}
namespace N {
struct X {};
namespace N {
struct Foo {
  struct N::X *foo(); // expected-error {{no struct named 'X' in namespace 'N::N'}}
};
} // namespace N
} // namespace N
