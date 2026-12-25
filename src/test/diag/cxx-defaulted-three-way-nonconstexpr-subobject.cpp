/* [class.spaceship]/3 [dcl.fct.def.default]/3: a defaulted <=> that calls a
   subobject's non-constexpr < is not constexpr-compatible */
/* diag-flags: -std=c++20 */
namespace std {
struct strong_ordering {
    int v;
    static const strong_ordering less, equal, greater;
    constexpr strong_ordering(int x = 0) : v(x) {}
    constexpr operator int() const { return v; }
};
constexpr strong_ordering strong_ordering::less{-1};
constexpr strong_ordering strong_ordering::equal{0};
constexpr strong_ordering strong_ordering::greater{1};
} // namespace std
struct M {
    int v;
    constexpr bool operator==(const M &o) const { return v == o.v; }
    bool operator<(const M &o) const { return v < o.v; }
};
struct C {
    M m;
    constexpr std::strong_ordering operator<=>(const C &) const = default;
    constexpr bool operator==(const C &) const = default;
};
