// [temp.arg.nontype], [temp.param]/8: arguments of pointer, reference
// and class type; equal values name one template parameter object.
struct S { int a; int b[2]; constexpr S(int a=0,int x=0,int y=0):a(a){b[0]=x;b[1]=y;} constexpr int sum() const { return a + b[0] + b[1]; } };
template <S s> int f() { static_assert(s.a == 1); return s.sum(); }
template <S s> const S *addr() { return &s; }
template <S s> const S *addr2() { return &s; }
template <int *p> int rd() { return *p; }
template <int &r> void wr(int v) { r = v; }
template <const S &s> int via() { return s.b[1]; }
template <char *p> int sz() { return p == nullptr; }
template <int (*fp)(int)> int call(int x) { return fp(x); }
template <class T, T v> struct K { static constexpr T value = v; T get() const { return v; } };
template <class T, class U> struct same { static constexpr bool v = false; }; template <class T> struct same<T, T> { static constexpr bool v = true; };
template <S s> struct Q { using T = decltype(s); }; static_assert(same<Q<S{1}>::T, S>::v);
int g = 5; int tw(int x) { return 2 * x; } constexpr S cs{1,2,3}; extern char ch[2];
union U { int i; float f; }; template <U u> int un() { const U *p = &u; return p->i; }
char ch[2]; int main() {
  if (f<S{1,2,3}>() != 6 || f<cs>() != 6) return 1;
  if (addr<S{1,2,3}>() != addr2<cs>() || addr<cs>()->b[1] != 3 || addr<S{}>() == addr<cs>()) return 2;
  if (rd<&g>() != 5) return 3; wr<g>(7); if (g != 7) return 4;
  if (via<cs>() != 3) return 6;
  if (sz<nullptr>() != 1 || sz<ch>() != 0) return 7; if (call<tw>(4) != 8 || call<&tw>(1) != 2) return 8;
  if (K<int *, &g>::value != &g || *K<int *, &g>().get() != 7) return 9;
  if (K<S, cs>::value.b[0] != 2) return 10; if (un<U{4}>() != 4) return 11;
  const S *own = &cs; if (own == addr<cs>()) return 12;
}
