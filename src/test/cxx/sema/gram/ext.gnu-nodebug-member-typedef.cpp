// RUN: %clang_cc1 -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext.gnu] nodebug on a member typedef or alias (libc++'s _LIBCPP_NODEBUG):
// debug information only, the declaration is an ordinary member typedef.
struct S {
  using type __attribute__((nodebug)) = int;
  typedef int __attribute__((nodebug)) other;
};
S::type x;
S::other y;
