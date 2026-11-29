/* cxx-run-flags: -std=c++20 */
/* [over.match.oper]/3.3, [over.built]: == of two operands of one enumeration
   type is the built-in one, though friends of the enumeration's class
   (found by argument-dependent lookup) take the class, which the
   enumeration converts to (libc++'s text_encoding::id). */
struct TE {
    enum class id { other, a };
    constexpr TE(id i) : m(i) {}
    id m;
    constexpr id mib() const { return m; }
    friend constexpr bool operator==(const TE &a, const TE &b) noexcept { return a.mib() == b.mib(); }
    friend constexpr bool operator==(const TE &e, id i) noexcept { return e.mib() == i; }
};
constexpr bool same(TE::id x, TE::id y) { return x == y; }
constexpr bool differ(TE::id x, TE::id y) { return x != y; }
static_assert(same(TE::id::a, TE::id::a) && !same(TE::id::a, TE::id::other));
static_assert(differ(TE::id::a, TE::id::other));
static_assert(same(TE::id::a, TE::id::a));
int main()
{
    TE t(TE::id::a);
    return t.m == TE::id::a && t == TE::id::a && !(t == TE::id::other) && t != TE(TE::id::other) ? 0 : 1;
}
