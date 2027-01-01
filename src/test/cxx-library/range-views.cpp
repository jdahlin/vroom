// the views that change a range [range.adaptors]
#if __cplusplus >= 202002L
#include <assert.h>
#include <list>
#include <map>
#include <ranges>
#include <sstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace r = std::ranges;
namespace v = std::views;

template <class R> static bool is(R &&range, std::initializer_list<int> want)
{
    auto w = want.begin();
    for (auto &&x : range)
        if (w == want.end() || x != *w++)
            return false;
    return w == want.end();
}
template <class R> static std::string joined(R &&parts)
{
    std::string s;
    for (auto &&part : parts) {
        s += '[';
        for (const char c : part)
            s += c;
        s += ']';
    }
    return s;
}
constexpr bool odd(int i)
{
    return i % 2;
}

static_assert([] {
    int n = 0;
    for (const int i : v::iota(1, 10) | v::filter(odd) |
                           v::transform([](int x) { return x * x; }) |
                           v::take(3))
        n += i;
    return n;
}() == 1 + 9 + 25);

static void lists()
{
    std::vector<int> a = {1, 2, 3, 4, 5, 6};
    std::list<int> l(a.begin(), a.end());

    auto f = a | v::filter(odd);
    static_assert(r::bidirectional_range<decltype(f)> &&
                  r::common_range<decltype(f)> &&
                  !r::range<const decltype(f)>);
    assert(is(f, {1, 3, 5}) && is(f | v::reverse, {5, 3, 1}));
    for (int &i : f)
        i += 10;
    assert(is(a, {11, 2, 13, 4, 15, 6}));
    for (int &i : a)
        i %= 10;

    int by = 3;
    auto t = a | v::transform([by](int i) { return i * by; });
    static_assert(r::random_access_range<decltype(t)> &&
                  r::sized_range<const decltype(t)>);
    assert(t.size() == 6 && t[2] == 9 && t.back() == 18);
    auto copy = t;
    copy = t;
    const auto &constant = copy;
    assert(is(constant, {3, 6, 9, 12, 15, 18}) &&
           constant.end() - constant.begin() == 6 && copy.begin() == copy.begin());
    r::iterator_t<const decltype(t)> ci = t.begin();
    assert(*ci == 3);

    assert(is(a | v::take(2), {1, 2}) && is(l | v::take(2), {1, 2}) &&
           is(l | v::take(9), {1, 2, 3, 4, 5, 6}) &&
           is(a | v::drop(4), {5, 6}) && is(l | v::drop(4), {5, 6}) &&
           is(a | v::drop(9), {}) && (l | v::drop(2)).size() == 4);
    assert(is(f | v::take(2), {1, 3}) && is(f | v::drop(2), {5}) &&
           is(v::iota(5) | v::take(3), {5, 6, 7}));
    static_assert(
        std::is_same_v<decltype(std::span<int>(a) | v::take(2)),
                       std::span<int>> &&
        std::is_same_v<decltype(std::string_view("a") | v::drop(1)),
                       std::string_view> &&
        std::is_same_v<decltype(v::iota(1, 9) | v::drop(1)),
                       r::iota_view<int, int>>);
    assert(is(v::iota(1, 9) | v::drop(6), {7, 8}));

    const auto small = [](int i) { return i < 4; };
    assert(is(a | v::take_while(small), {1, 2, 3}) &&
           is(l | v::drop_while(small), {4, 5, 6}));

    assert(is(l | v::reverse, {6, 5, 4, 3, 2, 1}) &&
           is(l | v::reverse | v::reverse, {1, 2, 3, 4, 5, 6}) &&
           is(a | v::take_while(small) | v::reverse, {3, 2, 1}));
    auto c = a | v::take_while(small) | v::common;
    static_assert(r::common_range<decltype(c)>);
    assert(std::vector<int>(c.begin(), c.end()).size() == 3);

    std::map<std::string, int> m = {{"a", 1}, {"b", 2}};
    assert(is(m | v::values, {1, 2}) && joined(m | v::keys) == "[a][b]");
    for (int &i : m | v::values)
        i *= 2;
    assert(m["b"] == 4);
}

static void parts()
{
    const std::vector<std::vector<int>> deep = {{}, {1, 2}, {}, {3}, {}};
    auto j = deep | v::join;
    static_assert(r::bidirectional_range<decltype(j)> &&
                  r::common_range<decltype(j)>);
    assert(is(j, {1, 2, 3}) && is(j | v::reverse, {3, 2, 1}));
    assert(is(v::iota(1, 4) | v::transform([](int i) {
                  return std::vector<int>(static_cast<size_t>(i), i);
              }) | v::join,
              {1, 2, 2, 3, 3, 3}));

    const std::string_view s = "a,bc,,d,";
    assert(joined(s | v::split(',')) == "[a][bc][][d][]" &&
           joined(s | v::lazy_split(',')) == "[a][bc][][d][]");
    const std::string_view arrows = "one->two->", arrow = "->";
    assert(joined(arrows | v::split(arrow)) == "[one][two][]" &&
           joined(arrows | v::lazy_split(arrow)) == "[one][two][]");
    assert(joined(std::string_view() | v::split(',')) == "");
    for (const auto part : arrows | v::split(arrow)) {
        assert(std::string_view(part.begin(), part.end()) == "one");
        break;
    }
}

static void streams()
{
    std::istringstream in("4 5 6 x");
    assert(is(r::istream_view<int>(in), {4, 5, 6}));
    std::istringstream words("7 8 9");
    assert(is(v::istream<int>(words) | v::filter(odd), {7, 9}));
    std::istringstream text("ab cd");
    text >> std::noskipws;
    assert(joined(v::istream<char>(text) | v::lazy_split(' ')) == "[ab][cd]");
}

int main()
{
    lists();
    parts();
    streams();
}
#else
int main()
{
}
#endif
