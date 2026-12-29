//% flags -std=c++26
// Packs of a class template indexed by a parameter of its member template
// (libc++ concat_view).
template <class... Vs> struct C {
  template <bool K> struct It;
  template <unsigned long N> static constexpr int size = sizeof(Vs...[N]);
  template <unsigned long N> using at = Vs...[N];
  template <unsigned long N> static constexpr auto f(Vs...[N] v) { if constexpr (N + 1 < sizeof...(Vs)) return f<N + 1>(Vs...[N + 1]()) + sizeof(v); else return sizeof(v); }
  template <unsigned long N> static constexpr auto g() { using V = Vs...[N]; V v{}; return v; }
  template <bool K> static constexpr int last = sizeof(Vs...[sizeof...(Vs) - 1 - K]);
};
static_assert(C<char, int, long long>::size<1> == 4);
static_assert(sizeof(C<char, int, long long>::at<2>) == 8);
static_assert(C<char, int, long long>::f<0>(0) == 13);
static_assert(sizeof(C<char, int, long long>::g<1>()) == 4);
static_assert(C<char, int, long long>::last<true> == 4);
template <class... Vs> template <bool K> struct C<Vs...>::It { template <unsigned long N> static constexpr int h() { return sizeof(Vs...[N]) + (N + 1 < sizeof...(Vs) ? int(sizeof(Vs...[N])) : 0); }
  template <unsigned long N> requires (N < 2) static constexpr Vs...[N] k(Vs...[N] *p) { return *p; } };
static_assert(C<char, int, long long>::It<true>::h<1>() == 8);
int main() { int i = 0; return C<char, int, long long>::It<true>::k<1>(&i); }
