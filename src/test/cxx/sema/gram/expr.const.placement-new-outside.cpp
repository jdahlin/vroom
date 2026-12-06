// RUN: %clang_cc1 -std=c++2c -fsyntax-only %s
// [expr.const]/5.16 with P2747's placement new: the storage of an object
// whose lifetime did not begin within the evaluation is not reused, as an
// assignment does not modify it; a local one is
inline void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }
int g;
constexpr bool outside() { new (&g) int(42); return true; }
static_assert(outside());
constexpr int inside()
{
    int i = 1;
    new (&i) int(42);
    return i;
}
static_assert(inside() == 42);
