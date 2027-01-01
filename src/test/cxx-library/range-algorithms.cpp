// the algorithms of std::ranges [algorithms], [specialized.algorithms]
#if __cplusplus >= 202002L
#include <algorithm>
#include <assert.h>
#include <forward_list>
#include <functional>
#include <iterator>
#include <list>
#include <memory>
#include <random>
#include <ranges>
#include <sstream>
#include <string>
#include <vector>

namespace r = std::ranges;
using Ints = std::vector<int>;

struct Person {
    std::string name;
    int age;
    bool operator==(const Person &) const = default;
};
static bool even(int i)
{
    return i % 2 == 0;
}

static_assert([] {
    int a[] = {3, 1, 2};
    r::sort(a);
    return a[0] == 1 && a[2] == 3 && r::is_sorted(a) &&
           r::binary_search(a, 2) && r::max(a) == 3;
}());

static void reading()
{
    const Ints a = {1, 2, 2, 3, 5, 8};
    const std::list<int> l(a.begin(), a.end());
    assert(r::all_of(a, [](int i) { return i > 0; }) && r::any_of(a, even) &&
           !r::none_of(l, even) && *r::find(l, 3) == 3 &&
           r::find(a, 4) == a.end() && *r::find_if(l, even) == 2 &&
           *r::find_if_not(a, even) == 1 && r::count(a, 2) == 2 &&
           r::count_if(l, even) == 3);
    assert(r::adjacent_find(l) == r::next(l.begin()) && r::equal(a, l) &&
           !r::equal(a, Ints{1}));
    const int pattern[] = {2, 3};
    assert(r::search(a, pattern).begin() == a.begin() + 2 &&
           *r::find_end(l, pattern).begin() == 2 &&
           r::search(l, Ints{9}).empty() &&
           r::search_n(a, 2, 2).begin() == a.begin() + 1 &&
           *r::find_first_of(a, pattern) == 2);
    const auto [i, j] = r::mismatch(a, Ints{1, 2, 4});
    assert(*i == 2);
    static_assert(std::is_same_v<decltype(j), const r::dangling>);
    assert(r::lexicographical_compare(l, Ints{1, 3}) &&
           r::includes(a, pattern) && !r::includes(a, Ints{4}) &&
           r::is_permutation(a, Ints{8, 5, 3, 2, 1, 2}) &&
           !r::is_permutation(a, Ints{8, 5, 3, 3, 1, 2}));
    int sum = 0;
    const auto done = r::for_each(a, [&](int x) { sum += x; });
    assert(sum == 21 && done.in == a.end());
    assert(*r::lower_bound(l, 2) == 2 && *r::upper_bound(a, 2) == 3 &&
           r::equal_range(a, 2).size() == 2 && !r::binary_search(l, 4));
    assert(r::min({3, 1, 2}) == 1 && r::max(1, 2) == 2 && r::min(l) == 1 &&
           r::max(l, r::greater()) == 1 && *r::max_element(l) == 8 &&
           r::clamp(9, 1, 5) == 5);
    const auto both = r::minmax(l);
    assert(both.min == 1 && both.max == 8 &&
           *r::minmax_element(a).max == 8 && r::minmax({4, 2}).min == 2);
    static_assert(std::is_same_v<decltype(r::find(Ints(), 1)), r::dangling>);
}

static void projections()
{
    std::vector<Person> p = {{"c", 30}, {"a", 10}, {"b", 20}};
    r::sort(p, {}, &Person::name);
    assert(p[0].age == 10 && p[2].age == 30);
    r::sort(p, r::greater(), &Person::age);
    assert(p[0].name == "c" && r::is_sorted(p, r::greater(), &Person::age));
    assert(r::find(p, "b", &Person::name)->age == 20 &&
           r::min_element(p, {}, &Person::age)->name == "a" &&
           r::max(p, {}, &Person::name).age == 30 &&
           r::lower_bound(p, 15, r::greater(), &Person::age)->name == "a" &&
           r::count_if(p, even, &Person::age) == 3);
    assert(r::equal(p, Ints{30, 20, 10}, {}, &Person::age));
    std::string names;
    r::transform(p, std::back_inserter(names),
                 [](const std::string &s) { return s[0]; }, &Person::name);
    assert(names == "cba");
    r::stable_sort(p, {}, [](const Person &x) { return x.age / 20; });
    assert(p[0].name == "a" && p[1].name == "c" && p[2].name == "b");
}

static void writing()
{
    Ints to;
    const std::forward_list<int> f = {1, 2, 3, 4, 5, 6};
    r::copy(f, std::back_inserter(to));
    assert(r::equal(f, to));
    int room[6] = {};
    assert(r::copy(to, room).out == room + 6 && room[5] == 6);
    assert(r::copy_n(to.begin(), 2, room + 4).in == to.begin() + 2 &&
           room[5] == 2);
    r::copy_backward(room, room + 4, room + 5);
    assert(room[4] == 4 && room[1] == 1);
    to.clear();
    r::copy_if(f, std::back_inserter(to), even);
    r::remove_copy(f, std::back_inserter(to), 2);
    r::remove_copy_if(f, std::back_inserter(to), even);
    assert((to == Ints{2, 4, 6, 1, 3, 4, 5, 6, 1, 3, 5}));
    const auto gone = r::remove(to, 1);
    to.erase(gone.begin(), gone.end());
    const auto odd = r::remove_if(to, [](int i) { return !even(i); });
    to.erase(odd.begin(), odd.end());
    assert((to == Ints{2, 4, 6, 4, 6}));
    r::replace(to, 4, 5);
    r::replace_if(to, even, 0);
    assert((to == Ints{0, 5, 0, 5, 0}));
    r::fill(to, 7);
    r::fill_n(to.begin(), 2, 1);
    int n = 0;
    r::generate_n(to.begin() + 3, 2, [&n] { return ++n; });
    assert((to == Ints{1, 1, 7, 1, 2}));
    const auto rest = r::unique(to);
    assert(rest.size() == 1 && to[1] == 7);
    std::istringstream in("1 1 2 2 2 3");
    to.clear();
    r::unique_copy(r::istream_view<int>(in), std::back_inserter(to));
    assert((to == Ints{1, 2, 3}));

    std::vector<std::string> from = {"x", "y"}, other = {"z", "w"};
    r::swap_ranges(from, other);
    assert(from[0] == "z");
    r::move(from, other.begin());
    assert(other[1] == "w");

    to = {1, 2, 3, 4, 5};
    r::reverse(to);
    assert(*r::rotate(to, to.begin() + 2).begin() == 5 && to[0] == 3);
    std::list<int> l(to.begin(), to.end());
    assert(*r::rotate(l, r::next(l.begin())).begin() == 3 && l.front() == 2);
    Ints sums;
    r::transform(to, l, std::back_inserter(sums), std::plus<>());
    assert(sums.size() == 5 && sums[0] == 5);
}

static void ordering()
{
    Ints a = {5, 3, 9, 1, 7};
    r::partial_sort(a, a.begin() + 2);
    assert(a[0] == 1 && a[1] == 3);
    r::nth_element(a, a.begin() + 2);
    assert(a[2] == 5);
    r::make_heap(a);
    assert(r::is_heap(a) && a[0] == 9 && r::pop_heap(a) == a.end());
    r::push_heap(a);
    r::sort_heap(a);
    assert(r::is_sorted(a) && r::is_sorted_until(a) == a.end());
    Ints first(2);
    r::partial_sort_copy(Ints{4, 2, 3}, first);
    assert((first == Ints{2, 3}));

    const Ints b = {3, 4, 9};
    Ints to;
    r::merge(a, b, std::back_inserter(to));
    assert(to.size() == 8 && r::is_sorted(to));
    to.clear();
    r::set_union(a, b, std::back_inserter(to));
    r::set_intersection(a, b, std::back_inserter(to));
    r::set_difference(a, b, std::back_inserter(to));
    r::set_symmetric_difference(a, b, std::back_inserter(to));
    assert((to == Ints{1, 3, 4, 5, 7, 9, 3, 9, 1, 5, 7, 1, 4, 5, 7}));
    to = {1, 4, 2, 3};
    r::inplace_merge(to, to.begin() + 2);
    assert((to == Ints{1, 2, 3, 4}));
    assert(r::partition(to, even).size() == 2 && r::is_partitioned(to, even) &&
           r::partition_point(to, even) == to.begin() + 2);
    to = {1, 2, 3, 4};
    assert(*r::stable_partition(to, even).begin() == 1 && to[1] == 4);
    to = {1, 3, 2};
    assert(r::next_permutation(to).found && to[0] == 2);
    assert(r::prev_permutation(to).found && to[1] == 3);

    std::mt19937 g(1);
    r::shuffle(to, g);
    assert(r::is_permutation(to, Ints{1, 2, 3}));
    Ints some;
    r::sample(r::iota_view(0, 100), std::back_inserter(some), 5, g);
    assert(some.size() == 5 && r::is_sorted(some));
    std::istringstream in("1 2 3 4 5 6");
    some.assign(3, 0);
    assert(r::sample(r::istream_view<int>(in), some.begin(), 3, g) ==
           some.end());
    assert(r::count(some, 0) == 0);
}

struct Throws {
    static inline int alive = 0, left = 0;
    Throws()
    {
        if (left-- == 0)
            throw 1;
        ++alive;
    }
    ~Throws()
    {
        --alive;
    }
};
static void memory()
{
    alignas(std::string) unsigned char room[4 * sizeof(std::string)];
    auto *s = reinterpret_cast<std::string *>(room);
    const std::string from[] = {"a long string that is not inside", "b"};
    const auto [in, out] =
        r::uninitialized_copy(from, r::subrange(s, s + 4));
    assert(in == from + 2 && out == s + 2 && s[0] == from[0]);
    r::uninitialized_fill(s + 2, s + 3, "c");
    r::uninitialized_value_construct_n(s + 3, 1);
    assert(s[2] == "c" && s[3].empty());
    assert(r::destroy(s, s + 4) == s + 4);
    r::construct_at(s, 3u, 'x');
    assert(*s == "xxx");
    r::destroy_at(s);

    alignas(Throws) unsigned char more[3 * sizeof(Throws)];
    auto *t = reinterpret_cast<Throws *>(more);
    Throws::left = 2;
    try {
        r::uninitialized_default_construct(t, t + 3);
        assert(false);
    } catch (int) {
        assert(Throws::alive == 0);
    }
}

int main()
{
    reading();
    projections();
    writing();
    ordering();
    memory();
}
#else
int main()
{
}
#endif
