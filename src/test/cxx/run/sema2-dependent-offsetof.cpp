/* cxx-run-flags: -std=c++20 -fsema2 */
/* offsetof, sizeof and alignof of a member or local class of a template, of
   the template itself and of its base, used inside it: the layout is the
   instantiation's ([temp.dep.constexpr]) */
typedef decltype(sizeof 0) size_t;
struct P { int a, b; };
template<int S> struct C {
  struct E { short acc[S]; int rest; struct In { char pad[S]; int b[4]; } a; };
  size_t in_member() { return __builtin_offsetof(E, rest); }
  size_t nested() { return __builtin_offsetof(E, a.b[2]); }
  template<int I> size_t indexed() { return __builtin_offsetof(E, a.b[I]); }
  size_t run(int i) { return __builtin_offsetof(E, a.b[i]); }
  size_t sizes() { E e; return sizeof(E) * 10000 + alignof(E) * 1000 + sizeof(e) - sizeof(decltype(e)); }
};
template<class T> size_t of() { return __builtin_offsetof(T, b); }
template<int S> size_t local() { struct L { char c[S]; int r; }; return __builtin_offsetof(L, r); }
template<int S> struct Self { char c[S]; int m; size_t f() { return __builtin_offsetof(Self, m); } };
template<int V> struct Value { static constexpr int v = V; };
template<int S> struct D {
  struct E { char c[S]; int rest; };
  static constexpr size_t v = __builtin_offsetof(E, rest);
  size_t m() { return sizeof(E) - __builtin_offsetof(E, rest); }
  size_t argument() { return Value<__builtin_offsetof(E, rest)>::v; }
  size_t bound() { char a[__builtin_offsetof(E, rest)]; return sizeof(a); }
  void claim() { static_assert(__builtin_offsetof(E, rest) == (S + 3) / 4 * 4, "offset"); }
  int member_bound[__builtin_offsetof(E, rest)];
};
template<int S> struct Base { char c[S]; int in_base; };
template<int S> struct Derived : Base<S> {
  int own;
  size_t base() { return __builtin_offsetof(Derived, in_base); }
  size_t mine() { return __builtin_offsetof(Derived, own); }
};
template<int S> struct Holder {
  struct B { char c[S]; int x; };
  struct E : B { int y; };
  size_t f() { return __builtin_offsetof(E, x) * 100 + __builtin_offsetof(E, y); }
};
/* a member class that nothing but offsetof asks for */
template<int S> struct Unused {
  struct E { char c[S]; int rest; struct In { int b[4]; } a; };
  template<int I> size_t indexed() { return __builtin_offsetof(E, a.b[I]); }
  size_t run(int i) { return __builtin_offsetof(E, a.b[i]); }
};
template<int S> struct Alone {
  struct E { char c[S]; int rest; };
  size_t f() { return __builtin_offsetof(E, rest); }
};
template<int S> struct Size {
  struct E { char c[S]; };
  struct alignas(16) F { char c[S]; };
  size_t f() { return sizeof(E) * 100 + alignof(F); }
};
int main() {
  C<64> c; C<6> c6; Self<20> s; D<8> d; D<13> d13; Derived<12> der; Holder<9> h;
  d.claim(); d13.claim();
  __builtin_printf("%zu %zu %zu %zu %zu %zu\n", c.in_member(), c6.in_member(), c.nested(), c.indexed<3>(), c6.run(1), c.sizes());
  __builtin_printf("%zu %zu %zu %zu\n", of<P>(), local<12>(), local<21>(), s.f());
  __builtin_printf("%zu %zu %zu %zu %zu %zu %zu\n", D<8>::v, D<13>::v, d.m(), d13.argument(), d13.bound(), sizeof(d13.member_bound) / sizeof(int), sizeof(d.member_bound));
  __builtin_printf("%zu %zu %zu\n", der.base(), der.mine(), h.f());
  Unused<40> u; Unused<44> u2; Alone<24> a; Size<7> z;
  __builtin_printf("%zu %zu %zu %zu\n", u.indexed<2>(), u2.run(3), a.f(), z.f());
}
