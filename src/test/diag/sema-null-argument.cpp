void a1(int *_Nonnull);
void a2(int, int *_Nonnull);
void b2(int, int *) __attribute__((nonnull));
void c1(int *) __attribute__((nonnull(1)));
struct S { S(int *_Nonnull); S(int, int *_Nonnull); S(char, int *) __attribute__((nonnull)); void operator()(int *_Nonnull); void operator+(int *_Nonnull); };
void z(S s) {
  a1(nullptr);
  a2(1, nullptr);
  b2(1, nullptr);
  c1(nullptr);
  S x(nullptr);
  S y(1, nullptr);
  S w('a', nullptr);
  s(nullptr);
  s + nullptr;
  S{nullptr};
}
struct M { __attribute__((nonnull)) void m(int *); __attribute__((nonnull(2))) void n(int *);
 M(int *p) __attribute__((nonnull)); void q(int *__attribute__((nonnull)) p);
 static void s(int *) __attribute__((nonnull(1))); };
void f2(int *) __attribute__((nonnull));
void y(M s) {
  s.m(nullptr);
  s.n(0);
  M t(nullptr);
  s.q(nullptr);
  M::s(0);
}
