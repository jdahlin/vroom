// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify -verify-ignore-unexpected=note %s
// [expr.eq]/3.1: folded PointerCast of string literals with different encodings.
#define fold(x) (__builtin_constant_p(x) ? (x) : (x))
static_assert(fold((const char *)u"A" != (const char *)"\0A\0x"), "");
static_assert(fold((const char *)u"A" != (const char *)"A\0\0x"), "");
constexpr bool may_overlap = fold((const char *)u"A" != (const char *)"xA\0\0\0x" + 1); // expected-error {{must be initialized by a constant expression}}
