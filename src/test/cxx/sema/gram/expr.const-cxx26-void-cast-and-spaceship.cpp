// RUN: %clang_cc1 -std=c++2c -fsyntax-only -verify %s
// expected-no-diagnostics
constexpr int x = 42;
constexpr const void *vp = &x;
static_assert(*static_cast<const int *>(vp) == 42);
static_assert(static_cast<int *>(static_cast<void *>(nullptr)) == nullptr);
