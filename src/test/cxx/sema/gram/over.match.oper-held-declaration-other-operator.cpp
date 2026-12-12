// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [over.match.oper]/3: a declaration in error that spells operator& may
// declare no operator, (CWG334's comma expression keeps its meaning).
namespace cwg334 {
template <typename T> void f() {
  T x;
  f((x, 123));
}
struct S {
  friend S operator,(S, int);
  friend void f(S);
};
}
template <typename T> class operator&<T *> {};
// expected-error@-1 {{declaration of anonymous class must be a definition}}
// expected-error@-2 {{declaration does not declare anything}}
namespace cwg334 {
template void f<S>();
}
