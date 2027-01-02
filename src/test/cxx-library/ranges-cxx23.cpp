// what C++23 added to ranges: zip and contains
// since 23
#include <algorithm>
#include <array>
#include <assert.h>
#include <forward_list>
#include <ranges>
#include <string>
#include <vector>

static constexpr bool sums()
{
    const std::array a = {1, 2, 3};
    std::array b = {10, 20, 30, 40};
    int sum = 0;
    for (auto [x, y] : std::views::zip(a, b)) {
        sum += x * y;
        y = 0; // (a reference into b)
    }
    return sum == 140 && b[2] == 0 && b[3] == 40;
}
static_assert(sums());
static_assert(std::ranges::contains(std::array{1, 2, 3}, 2));
static_assert(!std::ranges::contains(std::array{1, 2, 3}, 4));

int main()
{
    std::vector<int> keys = {1, 2, 3};
    std::vector<std::string> names = {"a", "b", "c"};
    auto both = std::views::zip(keys, names);
    static_assert(std::ranges::random_access_range<decltype(both)>);
    static_assert(std::ranges::common_range<decltype(both)>);
    static_assert(std::ranges::sized_range<decltype(both)>);
    static_assert(std::is_same_v<std::ranges::range_reference_t<decltype(both)>,
                                 std::tuple<int &, std::string &>>);
    static_assert(std::is_same_v<std::ranges::range_value_t<decltype(both)>,
                                 std::tuple<int, std::string>>);
    std::ranges::iter_swap(both.begin(), both.begin() + 1);
    assert((keys == std::vector{2, 1, 3}));
    assert((names == std::vector<std::string>{"b", "a", "c"}));
    both[0] = std::tuple(7, "b");
    assert(keys[0] == 7);
    keys[0] = 2;
    assert(both.size() == 3 && std::get<1>(both[1]) == "a");
    assert(both.end() - both.begin() == 3);

    // a range without an end, and one that goes one way
    std::forward_list<char> letters = {'x', 'y'};
    std::string text;
    for (auto [i, c] : std::views::zip(std::views::iota(1u), letters))
        text += std::to_string(i) + c;
    assert(text == "1x2y");
    static_assert(
        !std::ranges::bidirectional_range<
            decltype(std::views::zip(std::views::iota(1u), letters))>);

    const auto fixed = std::views::zip(keys);
    assert(std::ranges::contains(fixed, std::tuple(2)));
    assert(std::ranges::empty(std::views::zip()));
}
