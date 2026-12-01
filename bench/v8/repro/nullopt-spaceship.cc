#include <compare>
struct N {
  struct Tag { explicit Tag() = default; };
  constexpr explicit N(Tag, Tag) noexcept {}
  constexpr friend std::strong_ordering operator<=>(N, N) = default;
};
