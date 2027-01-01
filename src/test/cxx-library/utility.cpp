// <type_traits>, <utility>, <tuple> and <compare> of headers/cxx.  Each line of main is a check; the exit status is the
// number of the first that fails.
#include <compare>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

#define CHECK(...)                                                                                                     \
    if (!(__VA_ARGS__))                                                                                                \
    return __LINE__ % 255 + 1

namespace
{

struct MoveOnly {
    int value;
    explicit MoveOnly(int v) : value(v) {}
    MoveOnly(MoveOnly &&other) noexcept : value(other.value) { other.value = -1; }
    MoveOnly &operator=(MoveOnly &&other) noexcept
    {
        value = other.value;
        other.value = -1;
        return *this;
    }
};
struct Base {
    int member = 4;
    int twice(int x) const { return 2 * x + member; }
};
struct Derived : Base {
};
struct ExplicitDefault {
    explicit ExplicitDefault() = default;
};
struct NoAssign {
    const int value = 1;
};
struct Empty {
};
enum class Colour : unsigned char { Red = 3 };
struct Own {
    int value;
    friend void swap(Own &a, Own &b) noexcept
    {
        int old = a.value;
        a.value = b.value + 100;
        b.value = old + 100;
    }
};

// [meta]
static_assert(std::is_same_v<std::decay_t<const int (&)[3]>, const int *>);
static_assert(std::is_same_v<std::conditional_t<true, int, void>, int>);
static_assert(std::is_same_v<std::conditional<false, int, void>::type, void>);
static_assert(std::is_same_v<std::common_type_t<int, long, char>, long>);
static_assert(std::is_same_v<std::underlying_type_t<Colour>, unsigned char>);
static_assert(std::is_same_v<std::make_unsigned_t<const long>, const unsigned long>);
static_assert(std::is_invocable_v<int (Base::*)(int) const, const Derived &, int>);
static_assert(!std::is_invocable_v<int (Base::*)(int), const Base &, int>);
static_assert(std::is_invocable_r_v<void, int (*)(int), char>);
static_assert(std::is_same_v<std::invoke_result_t<int Base::*, Base &>, int &>);
static_assert(std::conjunction_v<> && !std::disjunction_v<>);
static_assert(std::is_swappable_v<MoveOnly> && !std::is_swappable_v<NoAssign> && std::is_swappable_v<MoveOnly[2]>);
static_assert(!std::is_swappable_v<void> && std::is_nothrow_swappable_v<Own>);
static_assert(std::is_copy_constructible_v<int> && !std::is_copy_constructible_v<void>);
static_assert(!std::is_copy_constructible_v<MoveOnly>);

// [pairs], [tuple]: what can be made and assigned
static_assert(!std::is_copy_constructible_v<std::pair<int, MoveOnly>>);
static_assert(std::is_move_assignable_v<std::pair<int, MoveOnly>>);
static_assert(!std::is_copy_assignable_v<std::pair<int, MoveOnly>>);
static_assert(!std::is_copy_assignable_v<std::pair<int, NoAssign>>);
static_assert(std::is_copy_assignable_v<std::pair<int &, int>>);
static_assert(std::is_trivially_copy_constructible_v<std::pair<int, int>>);
static_assert(std::is_trivially_copy_constructible_v<std::tuple<int, char>>);
static_assert(!std::is_convertible_v<int, std::tuple<MoveOnly>> && std::is_constructible_v<std::tuple<MoveOnly>, int>);
static_assert(!std::is_constructible_v<std::tuple<int, int>, int>);
static_assert(!std::is_copy_assignable_v<std::tuple<int, NoAssign>>);
static_assert(std::is_convertible_v<std::pair<char, short>, std::tuple<int, long>>);
static_assert(std::is_default_constructible_v<std::tuple<ExplicitDefault, int>>);
static_assert(std::is_same_v<decltype(std::tuple_cat(std::tuple<int &>(std::declval<int &>()), std::pair<char, long>())),
                             std::tuple<int &, char, long>>);
static_assert(std::is_same_v<std::tuple_element_t<1, const std::tuple<int, char>>, const char>);
static_assert(sizeof(std::tuple<int, Empty>) == sizeof(int));

constexpr int sum(std::index_sequence<>) { return 0; }
template <std::size_t... I> constexpr int sum(std::index_sequence<I...>) { return (int(I) + ...); }
static_assert(sum(std::make_index_sequence<5>{}) == 10);
static_assert(std::get<1>(std::make_tuple(1, 2L, 'c')) == 2);
static_assert(std::tuple(1, 2) < std::tuple(1, 3L) && !(std::tuple(2, 0) < std::tuple(1, 9)));
static_assert(std::pair(1, 2) < std::pair(2, 1) && std::pair(1, 2) != std::pair(1, 3));
#if __cplusplus >= 202002L
static_assert((1 <=> 2) < 0 && std::is_lteq(2 <=> 2) && (0.0 <=> __builtin_nan("")) == std::partial_ordering::unordered);
static_assert(std::is_same_v<decltype(std::pair(1, 1.0) <=> std::pair(1, 1.0)), std::partial_ordering>);
static_assert(std::is_same_v<std::common_comparison_category_t<std::strong_ordering, std::weak_ordering>,
                             std::weak_ordering>);
static_assert(std::is_void_v<std::common_comparison_category_t<std::strong_ordering, int>>);
static_assert(std::cmp_less(-1, 1u) && !std::in_range<unsigned char>(256) && std::cmp_equal(3u, 3));
#endif

} // namespace

int main()
{
    std::pair<int, MoveOnly> p(1, MoveOnly(2));
    std::pair<int, MoveOnly> q(std::move(p));
    CHECK(q.second.value == 2 && p.second.value == -1);
    p = std::move(q);
    CHECK(p.second.value == 2 && q.second.value == -1);
    std::pair<Base, MoveOnly> pieces(std::piecewise_construct, std::tuple<>(), std::forward_as_tuple(7));
    CHECK(pieces.first.member == 4 && pieces.second.value == 7);

    int a = 1, b = 2;
    std::tie(a, b) = std::make_pair(5, 6);
    CHECK(a == 5 && b == 6);
    std::tie(a, std::ignore) = std::tuple<int, MoveOnly>(8, MoveOnly(9));
    CHECK(a == 8);
    std::pair<int &, int &> references(a, b);
    references = std::pair<int, int>(10, 11);
    CHECK(a == 10 && b == 11);

    std::tuple<int, MoveOnly, char> t(1, MoveOnly(2), 'x');
    auto u = std::move(t);
    CHECK(std::get<1>(u).value == 2 && std::get<1>(t).value == -1 && std::get<char>(u) == 'x');
    auto [x, y, z] = std::move(u);
    CHECK(x == 1 && y.value == 2 && z == 'x');
    auto all = std::tuple_cat(std::make_tuple(1, 2), std::tuple<>(), std::make_pair(3, MoveOnly(4)));
    CHECK(std::get<2>(all) == 3 && std::get<3>(all).value == 4);
    CHECK(std::apply([](int i, int j, int k, const MoveOnly &m) { return i + j + k + m.value; }, all) == 10);
    CHECK(std::apply(&Base::twice, std::tuple<Derived, int>(Derived(), 3)) == 10);
    CHECK(std::make_from_tuple<MoveOnly>(std::make_tuple(12)).value == 12);

    Own first{1}, second{2};
    std::pair<Own, int> left(first, 3), right(second, 4);
    swap(left, right);
    CHECK(left.first.value == 102 && right.first.value == 101 && left.second == 4);
    int rows[2][2] = {{1, 2}, {3, 4}}, others[2][2] = {{5, 6}, {7, 8}};
    std::swap(rows, others);
    CHECK(rows[1][1] == 8 && others[0][0] == 1);
    CHECK(std::exchange(a, 20) == 10 && a == 20);
    std::tuple<std::tuple<int>> nested(std::tuple<int>(3));
    CHECK(std::get<0>(std::get<0>(nested)) == 3);
    // {} is a value, not one of the library's own tags
    const std::pair<std::string, int *> made = {{}, &a};
    CHECK(made.first.empty() && made.second == &a);
    return 0;
}
