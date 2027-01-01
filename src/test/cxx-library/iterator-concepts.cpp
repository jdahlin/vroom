// C++20's concepts of iterators and ranges [iterator.concepts], [range.req], and what is built on them
#if __cplusplus >= 202002L
#include <array>
#include <assert.h>
#include <deque>
#include <forward_list>
#include <iterator>
#include <list>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace r = std::ranges;
template <class T> using It = typename T::iterator;

static_assert(std::contiguous_iterator<int *> &&
              std::contiguous_iterator<const std::string *>);
static_assert(std::contiguous_iterator<It<std::vector<int>>>);
static_assert(std::random_access_iterator<It<std::deque<int>>> &&
              !std::contiguous_iterator<It<std::deque<int>>>);
static_assert(std::bidirectional_iterator<It<std::list<int>>> &&
              !std::random_access_iterator<It<std::list<int>>>);
static_assert(std::bidirectional_iterator<It<std::map<int, int>>> &&
              std::bidirectional_iterator<It<std::set<int>>>);
static_assert(std::forward_iterator<It<std::forward_list<int>>> &&
              !std::bidirectional_iterator<It<std::forward_list<int>>>);
static_assert(std::forward_iterator<It<std::unordered_map<int, int>>>);
static_assert(std::input_iterator<std::istream_iterator<int>> &&
              std::input_iterator<std::istreambuf_iterator<char>> &&
              !std::forward_iterator<std::istreambuf_iterator<char>>);
static_assert(std::output_iterator<std::ostream_iterator<int>, int> &&
              std::output_iterator<std::ostreambuf_iterator<char>, char> &&
              std::output_iterator<std::back_insert_iterator<std::string>,
                                   char> &&
              !std::input_iterator<std::ostream_iterator<int>>);
static_assert(std::output_iterator<int *, int> &&
              !std::output_iterator<const int *, int>);
static_assert(std::random_access_iterator<std::reverse_iterator<int *>> &&
              std::input_iterator<std::move_iterator<int *>>);
static_assert(!std::input_or_output_iterator<int> &&
              !std::input_or_output_iterator<void *> &&
              std::weakly_incrementable<int>);
static_assert(std::sized_sentinel_for<int *, const int *> &&
              std::sentinel_for<std::default_sentinel_t,
                                std::counted_iterator<int *>> &&
              std::sentinel_for<std::unreachable_sentinel_t, int *>);
static_assert(std::contiguous_iterator<std::counted_iterator<int *>> &&
              std::bidirectional_iterator<
                  std::counted_iterator<It<std::list<int>>>>);
static_assert(std::is_same_v<std::iter_value_t<const int *>, int> &&
              std::is_same_v<std::iter_reference_t<const int *>,
                             const int &> &&
              std::is_same_v<std::iter_rvalue_reference_t<int *>, int &&> &&
              std::is_same_v<std::iter_difference_t<int *>, std::ptrdiff_t>);
static_assert(std::is_same_v<std::indirect_result_t<int (*)(int), int *>,
                             int> &&
              std::indirect_unary_predicate<bool (*)(int), int *> &&
              std::sortable<int *> && !std::sortable<const int *> &&
              std::permutable<std::string *>);

// an iterator of C++20 alone, and one of C++17
struct Numbers {
    using value_type = int;
    using difference_type = int;
    int n = 0;
    int operator*() const
    {
        return n;
    }
    Numbers &operator++()
    {
        ++n;
        return *this;
    }
    Numbers operator++(int)
    {
        return {n++};
    }
    bool operator==(const Numbers &) const = default;
    bool operator==(int end) const
    {
        return n == end;
    }
};
static_assert(std::forward_iterator<Numbers> &&
              std::sentinel_for<int, Numbers>);
struct Counter {
    int last;
    Numbers begin() const
    {
        return {};
    }
    int end() const
    {
        return last;
    }
};
static_assert(r::forward_range<Counter> && !r::common_range<Counter> &&
              !r::sized_range<Counter> && !r::view<Counter> &&
              std::is_same_v<r::sentinel_t<Counter>, int>);

namespace mine
{
struct Bag {
    int a[2] = {4, 5};
};
inline int *begin(Bag &b)
{
    return b.a;
}
inline int *end(Bag &b)
{
    return b.a + 2;
}
} // namespace mine
static_assert(r::contiguous_range<mine::Bag &> &&
              !r::range<const mine::Bag &> && !r::range<int>);
static_assert(r::contiguous_range<std::vector<int>> &&
              r::contiguous_range<std::string> && r::contiguous_range<int[3]> &&
              r::random_access_range<std::deque<int>> &&
              r::bidirectional_range<std::map<int, int>>);
static_assert(r::view<std::string_view> && r::view<std::span<int>> &&
              !r::view<std::string> && r::viewable_range<std::string &> &&
              r::borrowed_range<std::string_view> &&
              !r::borrowed_range<std::string>);
static_assert(std::is_same_v<r::borrowed_iterator_t<std::string>, r::dangling>);

int main()
{
    int a[] = {1, 2, 3, 4};
    assert(r::begin(a) == a && r::end(a) == a + 4 && r::size(a) == 4 &&
           r::ssize(a) == 4 && !r::empty(a) && r::data(a) == a &&
           *r::rbegin(a) == 4 && *r::cbegin(a) == 1);
    mine::Bag b;
    assert(*r::begin(b) == 4 && r::size(b) == 2);
    assert(r::distance(Counter{7}) == 7 && r::empty(Counter{0}));
    std::list<int> l = {1, 2, 3};
    assert(*r::next(l.begin(), 2) == 3 && r::next(l.begin(), l.end()) == l.end() &&
           *r::prev(l.end()) == 3 && r::distance(l) == 3);
    int *p = a;
    assert(r::advance(p, 6, a + 4) == 2 && p == a + 4);
    r::iter_swap(p - 4, p - 1);
    assert(a[0] == 4 && a[3] == 1);

    int sum = 0;
    for (std::counted_iterator c(l.begin(), 2); c != std::default_sentinel; ++c)
        sum += *c;
    assert(sum == 3);
    std::string s = "text";
    std::string t = r::iter_move(&s);
    assert(t == "text");
}
#else
int main()
{
}
#endif
