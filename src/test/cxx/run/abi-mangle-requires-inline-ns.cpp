// [abi:expressions]: a requires-clause naming a class template inside an
// inline namespace (such as std::__1::numeric_limits<Dst>::lowest()).

namespace std {
inline namespace __1 {
template <typename T>
inline constexpr bool is_arithmetic_v = true;
template <typename T>
struct numeric_limits {
    static constexpr T lowest() { return 0; }
    static constexpr T max() { return 100; }
};
}
}

template <typename T>
concept IsNumeric = true;

template <typename Dst, typename Src>
  requires(IsNumeric<Src> && std::is_arithmetic_v<Dst> &&
           std::numeric_limits<Dst>::lowest() < std::numeric_limits<Dst>::max())
constexpr Dst checked_cast(Src value) {
    return static_cast<Dst>(value);
}

int main() {
    volatile long x = 42;
    return checked_cast<int>(static_cast<long>(x)) == 42 ? 0 : 1;
}
