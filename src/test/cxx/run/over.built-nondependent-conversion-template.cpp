/* [over.built], [temp.deduct.conv]: a built-in operator on a class whose
   implicit conversion function template has a type not depending on its
   parameters (an enable_if gate, defaulted): it converts as a plain
   conversion function when the gate holds, not at all when it does not;
   an explicit template takes no part (llvm-libc's BFloat16 x == 0 in V8's
   ieee754.cc).  Each part checked against clang++. */
namespace a {
template <bool B, class T = void> struct ei {};
template <class T> struct ei<true, T> { using type = T; };
template <class T> constexpr bool is_int = false;
template <> constexpr bool is_int<int> = true;
struct BF {
  unsigned short bits;
  template <typename ei<sizeof(float) == 4, int>::type = 0>
  constexpr operator float() const { return bits; }
  template <class T, typename ei<is_int<T>, int>::type = 0>
  constexpr explicit operator T() const { return 99; }
};
int eq(BF x) { return x == 0; }
float add(BF x) { return x + 1.5f; }
bool lt(BF x, double d) { return x < d; }
}
namespace b {
template <bool B, class T = void> struct ei {};
template <class T> struct ei<true, T> { using type = T; };
struct G {
  int v;
  operator int() const { return v; }
  template <class U = int, typename ei<sizeof(U) == 3, int>::type = 0>
  operator double() const { return 1e9; }
};
}
namespace d {
struct N {
  template <int K> operator float() const { return K; }
  operator int() const { return 4; }
};
}
int main()
{
    a::BF z{0}, t{3};
    if (!a::eq(z) || a::eq(t))
        return 1;
    if (a::add(t) != 4.5f)
        return 2;
    if (!a::lt(t, 3.5) || a::lt(t, 2.0))
        return 3;
    b::G g{5};
    if (g + 1 != 6)
        return 4;
    d::N n;
    if (n + 1 != 5)
        return 5;
    return 0;
}
