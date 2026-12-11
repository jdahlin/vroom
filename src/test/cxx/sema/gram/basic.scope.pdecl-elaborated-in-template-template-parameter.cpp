// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [basic.scope.pdecl]/7.2: class-key identifier in a template template
// parameter's own parameter declares the class in the enclosing
// namespace, as in the template's parameters (CWG481).
template <template <class H *> class> struct G {
  H *x;
};
H *q;
