// RUN: %clang_cc1 -std=c++20 -fsyntax-only %s
// [intro.object]/9: two empty base subobjects of one type (E through L and
// through R) have distinct addresses, so a constant expression that takes
// them for one object is not accepted; one empty base still converts
struct E {};
struct L : E {};
struct R : E {};
struct D : L, R { int x; };
constexpr bool same()
{
    D d{};
    return (E *)(L *)&d == (E *)(R *)&d;
}
static_assert(same()); /*% error */
struct F : E { int x; };
constexpr bool single()
{
    F f{};
    E *e = &f;
    return e == (E *)&f && static_cast<F *>(e) == &f;
}
static_assert(single());
