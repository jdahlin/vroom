// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [temp.dep.candidate]/1: a dependent call that neither the template
// definition's lookup nor argument-dependent lookup finds makes the
// explicit instantiation that instantiated it ill-formed (cwg524).
template <typename T> void f(T a, T b) { operator+(a, b); } // expected-error {{call to function 'operator+' that is neither visible in the template definition nor found by argument-dependent lookup}}
namespace N {
struct S {};
}
void operator+(N::S, N::S); // expected-note {{'operator+' should be declared prior to the call site or in namespace 'N'}}
template void f(N::S, N::S); // expected-note {{in instantiation of function template specialization 'f<N::S>' requested here}}
