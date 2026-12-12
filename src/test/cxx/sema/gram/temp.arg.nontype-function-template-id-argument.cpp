// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [over.over]/1, [temp.deduct.funcaddr]: a template-id naming function
// templates as a non-type template argument is resolved against the
// parameter's type, which deduces the U its arguments leave.
template <class T> void oneT() {}
template <class T, class U> void oneT(U) {}
template <void (*p)(int)> struct test {};
test<oneT<int> > ti;
