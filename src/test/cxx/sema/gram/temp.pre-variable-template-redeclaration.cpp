// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// [temp.pre]/2: a variable template is redeclared, not defined, by an
// extern declaration of the same template-parameters and type; an
// ill-formed redeclaration leaves the template its first declaration
// declared, so a later one is judged against it.
namespace a {
template <typename T> T v = T();
template <typename T> extern T v;
int n = v<int>;
}
namespace b {
template <typename T> extern T v;
template <typename T> extern T v;
template <typename T> T v = T(1);
int n = v<int>;
}
namespace c {
template <typename T, typename> T v; // expected-note 2 {{previous template declaration is here}}
template <typename T> T v; // expected-error {{too few template parameters in template redeclaration}}
template <typename T, typename, typename> T v; // expected-error {{too many template parameters in template redeclaration}}
}
