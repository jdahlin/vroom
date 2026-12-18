/* [class.spaceship]/1: a subobject with no <=> but == and < is compared by
   the synthesized three-way comparison; partial_ordering adds b < a and
   unordered.  [except.spec]/7: the defaulted <=> is non-throwing when the
   == and < it calls are. */
/* cxx-run-flags: -std=c++20 */
namespace std {
#define CATEGORY(NAME, CONVERSIONS)                                            \
    struct NAME                                                                \
    {                                                                          \
        signed char v;                                                         \
        static const NAME less, equal, equivalent, greater, unordered;         \
        CONVERSIONS                                                            \
        friend constexpr bool operator==(NAME a, int) noexcept                 \
        {                                                                      \
            return a.v == 0;                                                   \
        }                                                                      \
        friend constexpr bool operator<(NAME a, int) noexcept                  \
        {                                                                      \
            return a.v == -1;                                                  \
        }                                                                      \
        friend constexpr bool operator>(NAME a, int) noexcept                  \
        {                                                                      \
            return a.v == 1;                                                   \
        }                                                                      \
        friend constexpr bool operator<=(NAME a, int) noexcept                 \
        {                                                                      \
            return a.v == 0 || a.v == -1;                                      \
        }                                                                      \
        friend constexpr bool operator>=(NAME a, int) noexcept                 \
        {                                                                      \
            return a.v == 0 || a.v == 1;                                       \
        }                                                                      \
    };                                                                         \
    inline constexpr NAME NAME::less{-1}, NAME::equal{0},                      \
        NAME::equivalent{0}, NAME::greater{1}, NAME::unordered{2};
CATEGORY(partial_ordering, )
CATEGORY(weak_ordering,
         constexpr operator partial_ordering() const noexcept { return {v}; })
CATEGORY(strong_ordering,
         constexpr operator partial_ordering() const noexcept { return {v}; }
         constexpr operator weak_ordering() const noexcept { return {v}; })
#undef CATEGORY
} // namespace std

struct Val
{
    int v;
    constexpr bool operator==(const Val &o) const noexcept { return v == o.v; }
    constexpr bool operator<(const Val &o) const noexcept { return v < o.v; }
};
struct S
{
    Val a;
    int b;
    std::strong_ordering operator<=>(const S &) const = default;
};
struct W
{
    Val a;
    friend std::weak_ordering operator<=>(const W &, const W &) = default;
};
/* never equal, never less: unordered unless b < a */
struct Odd
{
    int v;
    bool operator==(const Odd &) const { return false; }
    bool operator<(const Odd &o) const { return v < o.v && v != 7; }
};
struct P
{
    Odd a;
    friend std::partial_ordering operator<=>(const P &, const P &) = default;
};

static_assert((S{{1}, 2} <=> S{{1}, 3}) < 0);
static_assert((S{{2}, 0} <=> S{{1}, 3}) > 0);
static_assert((S{{1}, 3} <=> S{{1}, 3}) == 0);
static_assert((W{{1}} <=> W{{2}}) < 0);
static_assert(noexcept(S{} <=> S{}));
static_assert(!noexcept(P{} <=> P{}));

int main()
{
    S x{{1}, 2}, y{{1}, 2}, z{{0}, 9};
    if ((x <=> y) != 0 || (z <=> x) >= 0 || (x <=> z) <= 0)
        return 1;
    if (!((W{{3}} <=> W{{3}}) == 0))
        return 2;
    P p{{1}}, q{{2}}, seven{{7}};
    if (!((p <=> q) < 0) || !((q <=> p) > 0))
        return 3;
    std::partial_ordering u = seven <=> seven;
    if (!(u > 0) && !(u < 0) && !(u == 0))
        return 0;
    return 4;
}
