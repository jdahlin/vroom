// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// T::Y<T> in a member-declaration of a class template, T a template
// parameter: without template, Y after a dependent nested-name-specifier
// is no template-name ([temp.names]/4), and no reading of the < makes the
// member a declaration (T:: nominates no class a declarator may declare a
// member of).  The member is erroneous with its diagnostic, not kept as
// tokens.
struct X { template <typename T> struct Y {}; };
template <typename T> struct Z {
  X::Y<T> x;
  T::Y<T> y; // expected-error {{use 'template' keyword to treat 'Y' as a dependent template name}} expected-warning {{missing 'typename' prior to dependent type name 'T::Y' is a C++20 extension}}
};
