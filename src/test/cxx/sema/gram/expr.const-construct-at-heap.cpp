// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.const]/5.16, [new.delete.placement]/2: std::construct_at on a
// destroyed heap object allocated by new.

namespace std {
using size_t = decltype(sizeof(0));
template <class T, class... Args>
constexpr void construct_at(void *p, Args &&...args) {
    ::new (p) T(static_cast<Args &&>(args)...);
}
} // namespace std

void *operator new(std::size_t, void *p) noexcept;

struct A {
    mutable int n = 1;
};

constexpr bool f()
{
    A *p = new A;
    p->~A();
    std::construct_at<A>(p);
    bool ok = (p->n == 1);
    delete p;
    return ok;
}
static_assert(f());
