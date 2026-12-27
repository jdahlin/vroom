//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* [temp.param]/6.4, /11: template parameters of placeholder types, called and
   mangled ([impl.clang]: Tn Da, Dc and Dk <type-constraint>) */
template <auto V> int f() { return sizeof V; }
template <auto *V> int g() { return *V; }
template <class T> concept I = sizeof(T) == 4;
template <I auto V> int h() { return V; }
template <decltype(auto) V> int d() { return sizeof V; }
template <auto... V> int p() { return (0 + ... + V); }
template <I auto... V> int q() { return (0 + ... + V); }
template <auto V> struct S { static constexpr auto v = V; int m() { return V; } };
template <auto V> int r(S<V>) { return V; }
template <auto V, decltype(V) W> int s() { return V + W; }
template <class T, auto V> struct A { int m(); };
template <class T, auto V> int A<T, V>::m() { return V + sizeof(T); }
template <class T> struct M { template <auto V> int m() { return V + sizeof(T); } };
template <auto V> auto w() { return V; }
template <template <auto> class TT> int tt() { return TT<3>().m(); }
template <auto V> inline constexpr auto k = V + 1;
template <class T, T V> int td(S<V>) { return V; }
constexpr int glob = 7;
template int f<1>(); template int f<'a'>(); template int g<&glob>(); template int h<3>();
template int d<4L>(); template int d<(glob)>(); template int p<1, 2L, 'c'>(); template int q<1, 2>(); template int p<>();
template int r<5>(S<5>); template int s<1, 2>(); template struct A<int, 3>; template int M<int>::m<3>();
template auto w<5>(); template int tt<S>(); 
int main() {
  if (f<1>() != 4 || f<'a'>() != 1 || g<&glob>() != 7 || h<3>() != 3) return 1;
  if (d<4L>() != 8 || p<1, 2L, 'c'>() != 102 || q<1, 2>() != 3) return 2;
  if (r(S<5>()) != 5 || s<1, 2>() != 3 || A<int, 3>().m() != 7 || M<int>().m<3>() != 7) return 3;
  if (w<5>() != 5 || tt<S>() != 3 || k<4L> != 5 || S<9>::v != 9) return 4;
  if (td(S<6L>()) != 6) return 5;
  return 0;
}
