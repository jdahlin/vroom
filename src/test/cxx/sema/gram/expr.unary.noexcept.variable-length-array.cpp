// RUN: %clang_cc1 -std=c++20 -fsyntax-only %s
// [expr.unary.noexcept] with [ext:clang_vla]: a variable length array
// named, subscripted, its address or its size taken cannot throw; a cast
// to a variably modified type may, as clang decides
void g(int n)
{
    int a[n];
    static_assert(noexcept(a));
    static_assert(noexcept(a[0]));
    static_assert(noexcept(&a));
    static_assert(noexcept(sizeof(a)));
    static_assert(noexcept(sizeof(int[n])));
    static_assert(!noexcept((int(*)[n])0));
}
