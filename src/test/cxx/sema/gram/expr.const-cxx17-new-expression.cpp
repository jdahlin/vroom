// RUN: %clang_cc1 -std=c++17 -fsyntax-only -verify %s
// [expr.const]/2.18 (C++17): a new-expression is no core constant
// expression before C++20, though a branch that does not run it is fine
constexpr int allocates(bool alloc) {
    if (alloc) {
        int *p = new int[1]; // expected-note {{dynamic memory allocation is not permitted in constant expressions until C++20}}
        delete[] p;
    }
    return 1;
}
static_assert(allocates(false) == 1, "");
static_assert(allocates(true) == 1, ""); // expected-error {{not an integral constant expression}} expected-note {{in call to}}
