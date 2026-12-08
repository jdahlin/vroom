// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// [basic.life]/4, [expr.const]/5.8: an element of an array delete[] ended
// is read outside its lifetime
constexpr int after(bool deleted) {
    int *p = new int[1];
    p[0] = 7;
    if (!deleted) {
        int r = p[0];
        delete[] p;
        return r;
    }
    delete[] p;
    return p[0]; // expected-note {{read of heap allocated object that has been deleted}}
}
static_assert(after(false) == 7);
static_assert(after(true) == 7); // expected-error {{not an integral constant expression}} expected-note {{in call to}}
