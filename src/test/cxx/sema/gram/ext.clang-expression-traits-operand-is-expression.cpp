// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// expected-no-diagnostics
// __is_lvalue_expr and __is_rvalue_expr take an expression, never a
// type-id: int() and (void)x, x are expressions here.
struct Class { Class(); };
int x;
int a1[__is_rvalue_expr(int()) ? 1 : -1];
int a2[!__is_lvalue_expr(Class()) ? 1 : -1];
int a3[__is_lvalue_expr((void)x, x) ? 1 : -1];
int a4[__is_rvalue_expr((void)x, 1) ? 1 : -1];
