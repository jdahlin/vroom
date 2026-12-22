// [class.compare]: defaulted == and <=> as members and friends, of arrays of categories, synthesized from == and <,
// returning auto, deleted ones, secondary operators, class templates, and the == a defaulted <=> declares
// std: c++20
namespace std {
struct strong_ordering; struct weak_ordering;
struct partial_ordering {
    signed char v;
    static const partial_ordering less, equivalent, greater, unordered;
    friend constexpr bool operator==(partial_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(partial_ordering a, int) { return a.v == -1; }
    friend constexpr bool operator>(partial_ordering a, int) { return a.v == 1; }
    friend constexpr bool operator<=(partial_ordering a, int) { return a.v == -1 || a.v == 0; }
    friend constexpr bool operator>=(partial_ordering a, int) { return a.v == 1 || a.v == 0; }
};
inline constexpr partial_ordering partial_ordering::less{-1}, partial_ordering::equivalent{0},
    partial_ordering::greater{1}, partial_ordering::unordered{-127};
struct weak_ordering {
    signed char v;
    static const weak_ordering less, equivalent, greater;
    constexpr operator partial_ordering() const { return {v}; }
    friend constexpr bool operator==(weak_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(weak_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator>(weak_ordering a, int) { return a.v > 0; }
};
inline constexpr weak_ordering weak_ordering::less{-1}, weak_ordering::equivalent{0}, weak_ordering::greater{1};
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
    constexpr operator partial_ordering() const { return {v}; }
    constexpr operator weak_ordering() const { return {v}; }
    friend constexpr bool operator==(strong_ordering a, int) { return a.v == 0; }
    friend constexpr bool operator<(strong_ordering a, int) { return a.v < 0; }
    friend constexpr bool operator>(strong_ordering a, int) { return a.v > 0; }
    friend constexpr bool operator<=(strong_ordering a, int) { return a.v <= 0; }
    friend constexpr bool operator>=(strong_ordering a, int) { return a.v >= 0; }
};
inline constexpr strong_ordering strong_ordering::less{-1}, strong_ordering::equal{0},
    strong_ordering::equivalent{0}, strong_ordering::greater{1};
}
extern "C" int printf(const char *, ...);
struct Old { int v; bool operator==(const Old &o) const { return v == o.v; } bool operator<(const Old &o) const { return v < o.v; } };
struct A { double a; double b; auto operator<=>(const A &) const = default; };
struct B : A { double c; double d; friend auto operator<=>(const B &, const B &) = default; };
struct C { Old o; int k; std::strong_ordering operator<=>(const C &) const = default; bool operator==(const C &) const = default; };
struct D { Old o; double k; std::partial_ordering operator<=>(const D &) const = default; bool operator<(const D &) const = default; };
struct E { int x; bool operator==(const E &) const = default; bool operator!=(const E &) const = default; };
struct F {}; 
struct G { F f; bool operator==(const G &) const = default; };
struct H { E e; int y; friend bool operator==(H, H) = default; };
struct S { unsigned char bits : 3; int i; std::strong_ordering operator<=>(const S &) const = default; };
struct N { };
struct M { N n; auto operator<=>(const M&) const = default; };
template <class T> struct P { T t; int n; auto operator<=>(const P &) const = default; };
template <class T> struct Q { T t; friend bool operator==(const Q &, const Q &) = default; };
template <class T> int o(const T &a, const T &b) { return (a < b) + 2 * (a > b) + 4 * (a == b) + 8 * (a != b); }
template <class T> constexpr bool eq = requires(T t) { t == t; };
static_assert(!eq<G> && eq<H> && !eq<M> && eq<P<int>>);
static_assert(P<int>{1, 2} < P<int>{1, 3} && S{1, 2} == S{1, 2} && noexcept(S{1, 2} == S{1, 2}));
static_assert(A{1, 3} < A{1, 4});
int main() {
  A a{1, 3}, a2{1, __builtin_nan("")};
  printf("%d %d %d\n", o(a, a), o(a, a2), o(a, A{0, 0}));
  B b, b2; b.a = b2.a = 1; b.b = b2.b = 3; b.c = b2.c = 4; b.d = 5; b2.d = 6;
  printf("%d %d\n", o(b, b), o(b, b2));
  printf("%d %d\n", o(C{{1}, 2}, C{{1}, 2}), o(C{{2}, 2}, C{{1}, 2}));
  printf("%d %d\n", D{{1}, 2} < D{{2}, 0}, D{{1}, 2} > D{{2}, 0});
  printf("%d %d\n", E{1} != E{2}, E{1} == E{1});
  printf("%d %d\n", H{{1}, 2} != H{{2}, 2}, H{{1}, 2} == H{{1}, 2});
  printf("%d %d\n", o(P<char>{1, 2}, P<char>{2, 1}), o(P<S>{{1, 1}, 2}, P<S>{{1, 1}, 1}));
  printf("%d %d\n", Q<int>{1} == Q<int>{1}, Q<double>{1} == Q<double>{2});
}
