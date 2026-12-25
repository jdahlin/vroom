// [temp.dep.type]/9: the current instantiation as a template argument names
// the specialization, whose explicit and partial specializations are chosen
extern "C" int printf(const char*,...);
template<class T> struct Base { T *me; };
template<class T> struct A : Base<A<T>> { T t; A *self(){ return this; }
  int g(){ Base<A> b; b.me = this; return b.me == this; } };
template<class T> struct tr { static constexpr int v = 1; };
template<class T> struct tr<A<T>> { static constexpr int v = 9; };
template<class T> int h(T *){ return sizeof(T); }
template<class T> struct C { T t[3]; static int k(){ return tr<C>::v; } int m(){ return h(this); } int n(){ return tr<A<T>>::v; } };
template<> struct tr<C<int>> { static constexpr int v = 5; };
int main(){ A<char> a; A<double> b; C<int> c; C<char> d;
 printf("%d %d %d %d %d %d %d\n", a.g(), b.self()==&b, c.k(), c.m(), d.m(), d.n(), d.k()); }
