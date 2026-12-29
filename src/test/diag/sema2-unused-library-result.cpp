//% flags -std=c++20
namespace std { template <class T> struct rr { using type = T; }; template <class T> struct rr<T &> { using type = T; };
template <class T> [[nodiscard]] constexpr typename rr<T>::type &&move(T &&x) noexcept { return static_cast<typename rr<T>::type &&>(x); }
template <class T> constexpr T &&forward(typename rr<T>::type &x) noexcept { return static_cast<T &&>(x); }
template <class T> [[nodiscard]] constexpr T *addressof(T &x) noexcept { return __builtin_addressof(x); }
template <class T> [[nodiscard("q")]] constexpr const T &as_const(T &x) noexcept { return x; } }
struct C { int a; }; int x;
constexpr C a = (0, C{1});
constexpr int b = (0, 1);
int c = (0, 1);
int d = (x, 1);
constexpr int e = (x, 1);
C g = (0, C{1});
C h = (x, C{1});
template <int N> int n = (N, 1);
struct D { int m = (x, 1); static const int q = (x, 1); };
[[nodiscard]] consteval int ce() { return 1; }
consteval int cf() { return 1; }
consteval C cg() { return {1}; }
consteval void cv() { }
void f(int i, C o) {
  ce();
  cf();
  cg();
  cv();
  std::move(i);
  std::forward<int>(i);
  std::addressof(i);
  std::as_const(i);
  std::move(o);
  (void)std::move(o);
  constexpr int e = (x, 1);
  static_assert((0, 1));
  int a[(0, 1)];
  int k = (0, i);
}
