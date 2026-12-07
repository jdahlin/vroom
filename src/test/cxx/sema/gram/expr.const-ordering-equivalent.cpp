// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
namespace std {
struct strong_ordering {
    int v;
    static const strong_ordering less, equal, greater;
    constexpr bool operator==(const strong_ordering &) const = default;
};
inline constexpr strong_ordering strong_ordering::less{-1};
inline constexpr strong_ordering strong_ordering::equal{0};
inline constexpr strong_ordering strong_ordering::greater{1};
}
static_assert((1 <=> 1) == std::strong_ordering::equal);
