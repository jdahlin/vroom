// [class.compare.default]/5: a defaulted operator<=> of a class template
// declares a defaulted operator== in each specialization, with the class
// (not when the <=> is used): V8's base::EnumSet, compared by == through a
// derived class.
namespace std {
struct strong_ordering {
    signed char value;
    static const strong_ordering less;
    static const strong_ordering equal;
    static const strong_ordering equivalent;
    static const strong_ordering greater;
    friend constexpr bool operator==(strong_ordering v, int) noexcept
    {
        return v.value == 0;
    }
    friend constexpr bool operator<(strong_ordering v, int) noexcept
    {
        return v.value < 0;
    }
    friend constexpr bool operator>(strong_ordering v, int) noexcept
    {
        return v.value > 0;
    }
    friend constexpr bool operator<=(strong_ordering v, int) noexcept
    {
        return v.value <= 0;
    }
    friend constexpr bool operator>=(strong_ordering v, int) noexcept
    {
        return v.value >= 0;
    }
};
inline constexpr strong_ordering strong_ordering::less{-1};
inline constexpr strong_ordering strong_ordering::equal{0};
inline constexpr strong_ordering strong_ordering::equivalent{0};
inline constexpr strong_ordering strong_ordering::greater{1};
} // namespace std

template <class E, class T = unsigned> class EnumSet {
  public:
    constexpr EnumSet() = default;
    constexpr explicit EnumSet(T bits) : bits_(bits) {}
    constexpr auto operator<=>(const EnumSet &) const = default;

  private:
    T bits_ = 0;
};

enum class Feature { a, b };
class Features : public EnumSet<Feature> {
  public:
    using EnumSet::EnumSet;
};

bool same(Features x, Features y) { return x == y; }
bool differ(EnumSet<Feature> x, EnumSet<Feature> y) { return x != y; }

int main()
{
    if (!same(Features(3), Features(3)) || same(Features(1), Features(2)))
        return 1;
    if (!differ(EnumSet<Feature>(1), EnumSet<Feature>(2)) ||
        differ(EnumSet<Feature>(4), EnumSet<Feature>(4)))
        return 2;
    return 0;
}
