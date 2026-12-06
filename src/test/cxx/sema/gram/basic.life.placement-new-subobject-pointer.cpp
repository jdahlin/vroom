// RUN: %clang_cc1 -std=c++2c -fsyntax-only %s
// [basic.life]/8: a pointer to a subobject of an object whose storage a
// placement new reuses (P2747 in constant evaluation) designates the new
// object's subobject
inline void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }
struct S { int x; int y[2]; };
struct T { S s; int z; };
constexpr int member()
{
    S s{1, {2, 3}};
    int *p = &s.x;
    int *q = &s.y[1];
    new (&s) S{4, {5, 6}};
    return *p * 10 + *q;
}
static_assert(member() == 46);
constexpr int nested()
{
    T t{{1, {2, 3}}, 4};
    int *p = &t.s.y[0];
    new (&t) T{{7, {8, 9}}, 10};
    return *p + t.z;
}
static_assert(nested() == 18);
