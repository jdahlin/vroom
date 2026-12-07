// RUN: %clang_cc1 -std=c++11 -fsyntax-only -verify %s
// [expr.const]: __builtin_is_aligned on a string literal with alignment > 1
// cannot be constant-evaluated.

static_assert(!__builtin_is_aligned(&"", 4), ""); // expected-error {{static assertion expression is not an integral constant expression}} expected-note {{cannot constant evaluate whether run-time alignment is at least 4}}
static_assert(__builtin_is_aligned(&"", 1), "");  // expected-warning {{checking whether a value is aligned to 1 byte is always true}}
