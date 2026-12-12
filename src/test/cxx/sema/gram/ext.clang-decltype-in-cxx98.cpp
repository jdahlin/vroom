// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext:clang_decltype]: __decltype is decltype in every edition.
// expected-no-diagnostics
typedef __decltype(sizeof(0)) size_t;
typedef __decltype(0) i;
struct F {
  void operator delete(void *, size_t);
};
int n = sizeof(__decltype(1.0));
