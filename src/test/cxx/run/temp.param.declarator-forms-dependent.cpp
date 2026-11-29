// [temp.param]/4, /17: non-type template parameters whose declarators use an
// earlier parameter's type, and in template template-parameters' heads.
extern "C" int printf(const char *, ...);
int g = 3; int arr[3] = {4,5,6};
int f(int x) { return x + 1; }
struct S { int m; };
template <class T, T *P> int a() { return *P; }
template <class T, T &R> int b() { return R; }
template <class T, T (&A)[3]> int c() { return A[1]; }
template <class T, T (*F)(T)> int d() { return F(1); }
template <class T, int T::*M> int e(T t) { return t.*M; }
template <class T, T *...P> int h() { return (0 + ... + *P); }
template <class T, T (&...F)(T)> int i() { return (0 + ... + F(2)); }
template <template <int &...> class TT> struct U { static int get() { return TT<g, g>::sum(); } };
template <int &...R> struct V { static int sum() { return (0 + ... + R); } };
template <template <int *> class TT> struct W { static int get() { return TT<&g>::sum(); } };
template <int *P> struct X { static int sum() { return *P; } };
template <int &R> struct Y;
template <int &R> struct Y { static int get() { return R; } };
template <class T> struct Z;
template <int &...R> struct Z<V<R...>> { static int get() { return sizeof...(R) + (0 + ... + R); } };
int main() {
  printf("%d %d %d %d\n", a<int,&g>(), b<int,g>(), c<int,arr>(), d<int,f>());
  printf("%d %d %d\n", e<S,&S::m>(S{9}), h<int,&g,&g>(), i<int,f,f>());
  printf("%d %d %d %d\n", U<V>::get(), W<X>::get(), Y<g>::get(), Z<V<g,g>>::get());
}
