// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.dynamic.cast]/7, /9.1 in a constant expression ([expr.const]/5.14
// lets it be one from C++20)
struct B {
    virtual ~B() = default;
    int x = 0;
};
struct W {
    int pad = 0;
    B b;
};
// /7: a data member is its own most derived object, not the enclosing one's
constexpr bool member_void() {
    W w;
    return dynamic_cast<void *>(&w.b) == static_cast<void *>(&w.b);
}
static_assert(member_void());
constexpr bool member_same() {
    W w;
    return dynamic_cast<B *>(&w.b) == &w.b;
}
static_assert(member_same());
// /9.1: the one BB derived from the A that v points to, though D has two
struct A {
    virtual ~A() = default;
    int a = 1;
};
struct BB : A {
    int b = 2;
};
struct L : BB {};
struct R : BB {};
struct D : L, R {};
constexpr bool through_left() {
    D d;
    A *a = static_cast<L *>(&d);
    return dynamic_cast<BB *>(a) == static_cast<BB *>(static_cast<L *>(&d));
}
static_assert(through_left());
constexpr int through_right() {
    D d;
    static_cast<R *>(&d)->b = 7;
    A *a = static_cast<R *>(&d);
    return dynamic_cast<BB *>(a)->b;
}
static_assert(through_right() == 7);
