//% flags -std=c++20
// Friend templates that a nested class of a class template defines have its
// access to a class that befriends the class template (libc++ adjacent_view).
template <class V, int N> struct Adj {
  template <bool C> class It; template <bool C> class Sent;
};
template <class V, int N> template <bool C> class Adj<V, N>::It { friend Adj; int cur = 1; public: It() = default; };
template <class V, int N> template <bool C> class Adj<V, N>::Sent { friend Adj; int end_ = 1; public:
  template <bool O> friend constexpr bool operator==(const It<O> &x, const Sent &y) { return x.cur == y.end_; }
  template <bool O> friend constexpr int operator-(const It<O> &x, const Sent &y) { return x.cur - y.end_; }
  friend constexpr int plain(const It<C> &x, const Sent &y) { return x.cur - y.end_; }
  template <bool O> friend constexpr auto g(const It<O> &x, const Sent &y) -> decltype(x.cur) { return x.cur; }
};
int main() { Adj<int, 2>::It<true> i; Adj<int, 2>::Sent<true> s; Adj<int, 2>::Sent<false> t; return (i == s) + (i - s) + plain(i, s) + (i == t) + (i - t) + g(i, t) - 3; }
