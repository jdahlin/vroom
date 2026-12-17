// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [temp.deduct.type]/8: dependent noexcept(B) is preserved structurally on
// function types, so multiple distinct noexcept parameters deduce cleanly.

template <class> struct One {
    static constexpr int value = -1;
};
template <class R, bool B> struct One<R (*)() noexcept(B)> {
    static constexpr int value = B;
};
static_assert(One<int (*)() noexcept>::value == 1);
static_assert(One<int (*)()>::value == 0);

template <class, class> struct Two;
template <class R, class S, bool A, bool B>
struct Two<R (*)() noexcept(A), S (*)() noexcept(B)> {
    static constexpr int value = 2 * A + B;
};
static_assert(Two<void (*)(), void (*)() noexcept>::value == 1);
static_assert(Two<void (*)() noexcept, void (*)()>::value == 2);
static_assert(Two<void (*)() noexcept, void (*)() noexcept>::value == 3);
static_assert(Two<void (*)(), void (*)()>::value == 0);
