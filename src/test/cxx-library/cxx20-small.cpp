// C++20's <bit>, <concepts>, <numbers>, <source_location>, <span>
#if __cplusplus >= 202002L
#include <assert.h>
#include <bit>
#include <concepts>
#include <numbers>
#include <source_location>
#include <span>
#include <string.h>
#include <string>
#include <vector>

using u8 = unsigned char;
static_assert(std::bit_cast<unsigned>(1.0f) == 0x3f800000);
static_assert(std::rotl(u8(0x81), 1) == 3 && std::rotr(u8(1), 1) == 0x80 &&
              std::rotl(1u, -1) == 0x80000000 && std::rotl(5u, 32) == 5);
static_assert(std::countl_zero(u8(1)) == 7 && std::countl_zero(0u) == 32 &&
              std::countl_one(u8(0xf0)) == 4 && std::countr_zero(8ull) == 3 &&
              std::countr_one(7u) == 3 && std::popcount(0xffu) == 8);
static_assert(std::has_single_bit(64u) && !std::has_single_bit(0u) &&
              std::bit_width(5u) == 3 && std::bit_floor(5u) == 4 &&
              std::bit_ceil(5u) == 8 && std::bit_ceil(u8(0)) == 1);
static_assert(std::endian::native == std::endian::little);
#if __cplusplus > 202002L
static_assert(std::byteswap(0x11223344) == 0x44332211 &&
              std::byteswap(static_cast<unsigned __int128>(1)) >> 120 == 1);
#endif

static_assert(std::numbers::pi > 3.14159 && std::numbers::e_v<float> < 2.72f);

struct Base {
};
struct Derived : Base {
};
struct Private : private Base {
};
struct Move {
    Move(Move &&);
    Move &operator=(Move &&);
};
static_assert(std::same_as<int, int> && !std::same_as<int, const int>);
static_assert(std::derived_from<Derived, Base> &&
              !std::derived_from<Private, Base>);
static_assert(std::convertible_to<int, double> &&
              !std::convertible_to<int *, int>);
static_assert(std::integral<char> && !std::integral<float> &&
              std::unsigned_integral<unsigned> && std::floating_point<double>);
static_assert(std::movable<Move> && !std::copyable<Move> &&
              std::regular<std::string> && std::semiregular<Base> &&
              !std::regular<Base>);
static_assert(std::totally_ordered<int> && !std::totally_ordered<Base>);
static_assert(std::equality_comparable_with<int, long> &&
              std::totally_ordered_with<std::string, const char *>);
static_assert(std::swappable<int[3]> && !std::swappable<const int>);
static_assert(std::predicate<bool (*)(int), int> &&
              std::invocable<void (*)()> &&
              !std::invocable<void (*)(), int>);
static_assert(std::assignable_from<int &, long> &&
              !std::assignable_from<int, int>);
static_assert(std::same_as<std::common_reference_t<int &, const int &>,
                           const int &> &&
              std::same_as<std::common_reference_t<int &, int &&>,
                           const int &> &&
              std::same_as<std::common_reference_t<Base &, Derived &>,
                           Base &> &&
              std::same_as<std::common_reference_t<int, long &>, long> &&
              std::same_as<std::common_reference_t<int &&, int &&>, int &&>);

static int line(std::source_location s = std::source_location::current())
{
    return static_cast<int>(s.line());
}

static constexpr int sum(std::span<const int> s)
{
    int n = 0;
    for (const int v : s)
        n += v;
    return n;
}
static constexpr int three[] = {1, 2, 3};
static_assert(sum(three) == 6 && sum(std::array<int, 2>{4, 5}) == 9);
static_assert(std::span(three).extent == 3 &&
              std::span(three).subspan<1>().extent == 2 &&
              std::span(three).first<2>().back() == 2 &&
              sizeof(std::span<int, 4>) == sizeof(int *));
static_assert(!std::is_convertible_v<std::span<const int>, std::span<int>> &&
              std::is_convertible_v<std::span<int, 3>, std::span<const int>> &&
              !std::is_constructible_v<std::span<int, 2>, std::span<int, 3>> &&
              !std::is_constructible_v<std::span<int>, std::vector<int>> &&
              std::is_constructible_v<std::span<const int>, std::vector<int>>);

int main()
{
    assert(line() == __LINE__);
    const auto here = std::source_location::current();
    assert(strstr(here.file_name(), "cxx20-small") &&
           strstr(here.function_name(), "main") && here.column() > 0);
    std::vector<int> v = {1, 2, 3, 4};
    std::span s(v);
    static_assert(std::same_as<decltype(s), std::span<int>>);
    s[0] = 10;
    assert(sum(v) == 19 && s.last(2).front() == 3 && s.subspan(1, 2).size() == 2);
    assert(std::as_bytes(s).size() == 16 && *s.rbegin() == 4);
    std::as_writable_bytes(s)[0] = std::byte(11);
    assert(v[0] == 11 && std::span<int>().empty());
    assert(std::span(v.begin(), v.end()).size() == 4 &&
           std::span(v.begin() + 1, 2)[0] == 2);
    int a = 1, b = 2;
    std::ranges::swap(a, b);
    assert(a == 2);
}
#else
int main()
{
}
#endif
