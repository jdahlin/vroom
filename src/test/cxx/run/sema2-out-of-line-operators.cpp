/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.mem.func], [over.oper]: operator functions of class templates defined
// outside them, the allocation and deallocation functions among them
namespace operators {
template<class T, int N> struct S {
  int v = N;
  S& operator+=(const S&);
  S& operator+=(T);
  S operator-() const noexcept(N > 0);
  S operator-(const S&) const;
  T& operator[](int);
  const T& operator[](int) const;
  auto operator()(T) -> decltype(T() + N);
  auto operator()(T, T) const;
  decltype(auto) operator*() &;
  decltype(auto) operator*() &&;
  S* operator->();
  S& operator++();
  S operator++(int);
  bool operator==(const S&) const;
  auto operator<=>(const S&) const;
  static void* operator new(decltype(sizeof 0));
  static void operator delete(void*);
  T t{};
};
template<class T, int N> S<T,N>& S<T,N>::operator+=(const S& o) { v += o.v; return *this; }
template<class T, int N> S<T,N>& S<T,N>::operator+=(T x) { v += x; return *this; }
template<class T, int N> S<T,N> S<T,N>::operator-() const noexcept(N > 0) { S r; r.v = -v; return r; }
template<class T, int N> S<T,N> S<T,N>::operator-(const S& o) const { S r; r.v = v - o.v; return r; }
template<class T, int N> T& S<T,N>::operator[](int) { return t; }
template<class T, int N> const T& S<T,N>::operator[](int) const { return t; }
template<class T, int N> auto S<T,N>::operator()(T x) -> decltype(T() + N) { return x + N; }
template<class T, int N> auto S<T,N>::operator()(T x, T y) const { return x * y; }
template<class T, int N> decltype(auto) S<T,N>::operator*() & { return (t); }
template<class T, int N> decltype(auto) S<T,N>::operator*() && { return N; }
template<class T, int N> S<T,N>* S<T,N>::operator->() { return this; }
template<class T, int N> S<T,N>& S<T,N>::operator++() { ++v; return *this; }
template<class T, int N> S<T,N> S<T,N>::operator++(int) { S r = *this; ++v; return r; }
template<class T, int N> bool S<T,N>::operator==(const S& o) const { return v == o.v; }
template<class T, int N> auto S<T,N>::operator<=>(const S& o) const { return v - o.v; }
template<class T, int N> void* S<T,N>::operator new(decltype(sizeof 0) n) { return __builtin_operator_new(n); }
template<class T, int N> void S<T,N>::operator delete(void* p) { __builtin_operator_delete(p); }
int run() { S<long, 2> a, b; a += b; a += 1L; b = -a; S<long,2> c = a - b; a[0] = 4; ++a; a++; auto* h = new S<long,2>; delete h;
  return a.v == 7 && b.v == -5 && c.v == 10 && a[0] == 4 && a(1) == 3 && a(3, 4) == 12 && *a == 4 && *S<long,2>() == 2 && a->v == 7 && a == a && (a <=> b) == 12 ? 0 : 1; }
}
int main() {
  if (operators::run() != 0)
    return 1;
  return 0;
}
