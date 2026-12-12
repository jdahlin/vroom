// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:gnu_attributes] visibility on a non-static data member is ignored
// (it has no symbol), without a warning; aligned before the class-key
// aligns the member it declares (the layout is checked against clang's).
// expected-no-diagnostics
struct X {
  __attribute__((visibility("hidden"))) __attribute__((aligned)) class A {} a;
  __attribute__((visibility("hidden"))) int b;
  int c __attribute__((visibility("default")));
};
int s = sizeof(X);
