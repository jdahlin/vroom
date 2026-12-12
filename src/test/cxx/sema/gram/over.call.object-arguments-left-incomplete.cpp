// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// [over.call.object]/1: a call of a class object takes its candidates from
// the object's class alone; an argument's class specialization, named only
// through a reference, is not instantiated (U<int()> would be ill-formed).
template <typename T> struct U { T t; };
struct Consumer {
  template <typename T> int operator()(const U<T> &);
};
template <typename T> U<T> &make();
Consumer c;
int n = sizeof(c(make<int()>()));
