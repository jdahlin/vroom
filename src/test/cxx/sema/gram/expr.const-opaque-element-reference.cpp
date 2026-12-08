// [expr.const]/5.8: std::move of an element of an array that is not usable in
// constant expressions designates it; reading it is refused, not out of bounds.
namespace std {
template <class T> constexpr T &&move(T &t) noexcept {
  return static_cast<T &&>(t);
}
} // namespace std
extern const int arr[3];
constexpr int g() { return std::move(arr[1]); }
static_assert(g() == 0); // expected-error {{}}
