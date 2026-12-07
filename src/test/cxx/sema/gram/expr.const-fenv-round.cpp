// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// expected-no-diagnostics
// An inexact operation depends on the rounding mode of the pragma.
#pragma STDC FENV_ROUND FE_DOWNWARD
static_assert(static_cast<double>(1.0f / 3.0f) < 1.0 / 3.0, "");
#pragma STDC FENV_ROUND FE_UPWARD
static_assert(static_cast<double>(1.0f / 3.0f) > 1.0 / 3.0, "");
