// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [expr.delete]/9, [conv.rval]: materializing a scalar prvalue temporary
// and passing its address to delete is not a constant expression.

static_assert((delete &(int &)(int &&)0, true)); // expected-error {{static assertion expression is not an integral constant expression}} expected-note {{delete of pointer '&0' that does not point to a heap-allocated object}} expected-note {{temporary created here}}
