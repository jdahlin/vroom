// RUN: %clang_cc1 -std=c++20 -fsyntax-only %s
// [expr.const]/5 with [expr.mptr.oper]: a constexpr member function called
// through a pointer to member on an element of an extern array is a
// constant expression when it reads nothing of the element; one that reads
// a member is not ([expr.const]/5.8)
struct S {
    int x;
    constexpr int f() const { return 42; }
    constexpr int g() const { return x; }
};
extern S a[2];
static_assert((a[0].*&S::f)() == 42);
static_assert((a[1].*&S::f)() == 42);
static_assert((a[1].*&S::g)() == 0); /*% error */
