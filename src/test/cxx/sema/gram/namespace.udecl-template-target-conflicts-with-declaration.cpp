// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [namespace.udecl]: a using-declaration of a class template whose name the
// namespace already declares as another entity conflicts with it.
namespace PR24033 {
  template<typename> struct st; // expected-note {{target of using declaration}}
}
namespace Y {
  template<typename> struct st; // expected-note {{conflicting declaration}}
  using PR24033::st; // expected-error {{target of using declaration conflicts with declaration already in scope}}
}
namespace Z {
  using PR24033::st;
  using PR24033::st;
}
