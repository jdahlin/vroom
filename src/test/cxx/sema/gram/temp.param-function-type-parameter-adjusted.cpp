// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [temp.param]/10: a non-type parameter whose type, a type parameter, is a
// function type is adjusted to a pointer to function; since C++17 its
// argument needs no linkage, so a function template's specialization of
// a local class is one.
// expected-no-diagnostics
namespace {
struct I {};
}
template <typename T1, typename T2> void foo() {}
template <typename T, T x> void bar() {}
void ok() {}
void *u() { return reinterpret_cast<void *>(bar<void(), ok>); }
inline void *g() {
  struct L {};
  return reinterpret_cast<void *>(bar<decltype(foo<L, I>), foo<L, I>>);
}
