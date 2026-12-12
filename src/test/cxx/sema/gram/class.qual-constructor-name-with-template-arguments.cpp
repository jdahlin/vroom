// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [class.qual]/2: in A<int>::A<int>(...) the name after :: is the
// injected-class-name, which names the constructor; a constructor name
// takes no template arguments (cwg147).
template <typename> struct A {
  template <typename T> A(T);
  static A a;
};
template <> A<int>::A<int>(A<int>::a); // expected-error {{qualified reference to 'A' is a constructor name rather than a template name in this context}}
