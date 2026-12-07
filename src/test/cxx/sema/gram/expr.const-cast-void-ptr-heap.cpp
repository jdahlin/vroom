// RUN: %clang_cc1 -std=c++26 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.const]/5.14 (P2738R1): C++26 cast from cv void* back to the type of
// a heap-allocated object.

constexpr bool f()
{
    int *p = new int(42);
    void *vp = p;
    int *q = static_cast<int *>(vp);
    bool ok = (*q == 42);
    delete p;
    return ok;
}
static_assert(f());
