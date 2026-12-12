// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify -Wno-c++11-extensions %s
// [ext:clang_pack_indexing] a template template-parameter pack's element,
// TT...[0], names a class template: before C++17 a type needs its
// arguments, and template arguments after it (C++2d's TT...[0]<int>) are
// not taken by clang 23.  Both are the template's own errors.
template <class T> struct Deduce { Deduce(T); };
// expected-note@+1 {{template is declared here}}
template <template <class> class... TT>
void deduced() {
  TT...[0] x = 1; // expected-error {{use of template template parameter 'TT' requires template arguments}}
}
void use() { deduced<Deduce>(); }

// expected-note@+1 {{template is declared here}}
template <template <class> class... TT>
struct S {
  typedef TT...[0]<int> a; // expected-error {{use of template template parameter 'TT' requires template arguments}} expected-error {{expected member name or ';' after declaration specifiers}}
};
