// What programs written for older libraries use, and a few calls that need care
#include <assert.h>
#include <cstddef>
#include <iterator>
#include <memory>
#include <string>
#include <type_traits>
#include <version>
#if __cplusplus >= 202002L
#include <algorithm>
#include <compare>
#endif

#if !__cpp_lib_any || !__cpp_lib_to_chars || !_VROOM_LIBRARY
#error
#endif

#pragma clang diagnostic ignored "-Wdeprecated-declarations"
struct Old : std::iterator<std::forward_iterator_tag, int> {
};
static_assert(std::is_same_v<std::iterator_traits<Old>::reference, int &>);
struct NoRange {
};
template <class T, class = void> constexpr bool has_cbegin = false;
template <class T>
constexpr bool has_cbegin<
    T, std::void_t<decltype(std::cbegin(std::declval<const T &>()))>> = true;
static_assert(has_cbegin<std::string> && !has_cbegin<NoRange>);
static_assert(sizeof(std::aligned_union_t<3, char, double>) == 8 &&
              std::aligned_union<1, int, short>::alignment_value == 4);
#if __cplusplus < 202002L
static_assert(std::is_same_v<std::result_of_t<int (*(char))(char)>, int>);
#endif

int main()
{
    // (0 is an index, though an iterator is a pointer)
    std::string s = "abc";
    s.insert(0, 2, 'x').insert(0, "y", 1).replace(0, 0, "z");
    assert(s == "zyxxabc");
    s.insert(s.begin(), '-');
    s.insert(s.end(), 2, '+');
    s.erase(s.begin() + 1);
    assert(s == "-yxxabc++" && s.erase(0, 4) == "abc++" &&
           s.erase(0).empty());

    alignas(16) char room[64];
    void *p = room + 1;
    size_t left = 63;
    assert(std::align(16, 32, p, left) == room + 16 && left == 48);
    assert(!std::align(16, 64, p, left) && p == room + 16);
#if __cplusplus >= 202002L
    const int a[] = {1, 2}, b[] = {1, 2, 3};
    assert(std::lexicographical_compare_three_way(a, a + 2, b, b + 3) < 0 &&
           std::lexicographical_compare_three_way(b, b + 3, b, b + 3) == 0);
#endif
}
