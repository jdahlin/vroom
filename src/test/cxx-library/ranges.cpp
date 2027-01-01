// <ranges> [ranges]: what is there of it
#if __cplusplus >= 202002L
#include <assert.h>
#include <list>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace r = std::ranges;
namespace v = std::views;

// a view of a program's own, by view_interface
struct Two : r::view_interface<Two> {
    const int *p;
    explicit Two(const int *x) : p(x)
    {
    }
    const int *begin() const
    {
        return p;
    }
    const int *end() const
    {
        return p + 2;
    }
};
static_assert(r::view<Two> && r::contiguous_range<Two> && r::sized_range<Two>);

struct Sum : r::range_adaptor_closure<Sum> {
    template <r::input_range R> constexpr int operator()(R &&x) const
    {
        int n = 0;
        for (const int i : x)
            n += i;
        return n;
    }
};
struct Twice : r::range_adaptor_closure<Twice> {
    template <r::input_range R> std::vector<int> operator()(R &&x) const
    {
        std::vector<int> to;
        for (const int i : x)
            to.push_back(2 * i);
        return to;
    }
};

static_assert(std::is_same_v<v::all_t<std::string &>, r::ref_view<std::string>> &&
              std::is_same_v<v::all_t<std::string>, r::owning_view<std::string>> &&
              std::is_same_v<v::all_t<std::string_view>, std::string_view>);
static_assert(r::random_access_range<r::iota_view<int>> &&
              r::view<r::iota_view<int, int>> &&
              r::common_range<r::iota_view<int, int>> &&
              !r::sized_range<r::iota_view<int>>);
static_assert((v::iota(1, 5) | Sum()) == 10 && v::iota(1, 5).size() == 4);
static_assert(v::empty<int>.size() == 0 && v::single(4).front() == 4);

int main()
{
    const int a[] = {5, 6, 7};
    const Two t(a);
    assert(t.size() == 2 && t.front() == 5 && t.back() == 6 && t[1] == 6 &&
           !t.empty() && t && t.data() == a);

    std::list<int> l = {1, 2, 3};
    r::subrange s(l);
    static_assert(r::sized_range<decltype(s)> &&
                  std::is_same_v<r::borrowed_subrange_t<std::list<int> &>,
                                 r::subrange<std::list<int>::iterator>>);
    assert(s.size() == 3 && s.next().size() == 2 && *s.next(2).begin() == 3);
    const auto [b, e] = s;
    assert(*b == 1 && e == l.end());
    const r::subrange q(a, a + 3);
    assert(q.size() == 3 && q[2] == 7 && r::equal_to()(q.front(), 5));
    const std::pair<const int *, const int *> two = q;
    assert(two.second == a + 3);

    assert((l | Sum()) == 6 && (l | Twice() | Sum()) == 12 &&
           (l | (Twice() | Twice()) | Sum()) == 24);
    assert((l | v::all).size() == 3);
    int n = 0;
    for (const int i : v::iota(3)) {
        if (i == 6)
            break;
        n += i;
    }
    assert(n == 12);
    n = 0;
    for (const int i : v::counted(l.begin(), 2))
        n += i;
    assert(n == 3);
    auto owned = v::all(std::vector<int>{1, 2});
    const auto moved = static_cast<decltype(owned) &&>(owned);
    assert(moved.size() == 2 && owned.empty());
    auto one = v::single(std::string("one"));
    one = v::single(std::string("other"));
    assert(one.front() == "other");
}
#else
int main()
{
}
#endif
