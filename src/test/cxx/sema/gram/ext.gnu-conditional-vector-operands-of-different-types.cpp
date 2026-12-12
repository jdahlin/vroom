// RUN: %clang_cc1 -std=c++98 -flax-vector-conversions=all -fsyntax-only -verify %s
// expected-no-diagnostics
// [ext:gnu_vector_size] ([impl.clang]): ?: with vector operands of
// different types of one size: the extended vector a GCC vector of the
// same lanes is, else the second operand's type.
typedef char char16 __attribute__((__vector_size__(16)));
typedef long long longlong16 __attribute__((__vector_size__(16)));
typedef char char16_e __attribute__((__ext_vector_type__(16)));
typedef long long longlong16_e __attribute__((__ext_vector_type__(2)));
void conditional(bool Cond, char16 c16, longlong16 ll16, char16_e c16e,
                 longlong16_e ll16e) {
  __typeof__(Cond ? c16 : c16e) *c16ep2 = &c16e;
  __typeof__(Cond ? c16e : c16) *c16ep3 = &c16e;
  __typeof__(Cond ? c16 : ll16) *c16p = &c16;
  __typeof__(Cond ? ll16e : c16e) *ll16ep = &ll16e;
  (void)(Cond ? ll16e : c16);
}
