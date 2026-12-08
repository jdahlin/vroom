// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [expr.delete]/2: delete[]'s operand is the pointer new[] gave, not another
// object's element whose place happens to look like it
struct H {
    int x;
};
constexpr void release(int *q) { delete[] q; } // expected-note {{delete of pointer '&h.x' that does not point to a heap-allocated object}}
constexpr int unrelated(bool wrong) {
    int *p = new int[1];
    H h{3};
    if (wrong)
        release(&h.x); // expected-note {{in call to}}
    else
        delete[] p;
    return 1;
}
static_assert(unrelated(false) == 1);
static_assert(unrelated(true) == 1); // expected-error {{not an integral constant expression}} expected-note {{in call to}}
// expected-note@10 {{declared here}}
