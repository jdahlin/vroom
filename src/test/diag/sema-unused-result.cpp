//% flags -std=c++20
struct [[nodiscard]] T { T(); ~T(); operator int(); };
struct [[nodiscard("why")]] R { R(); };
enum class [[nodiscard]] E { a };
[[nodiscard]] int f(); [[nodiscard("because")]] int g(); __attribute__((warn_unused_result)) int h(); [[gnu::warn_unused_result]] int h2(); [[clang::warn_unused_result]] int h3();
T t(); R r(); E e(); T &tr(); T *tp(); __attribute__((pure)) int p(); __attribute__((const)) int c();
struct C { [[nodiscard]] C(); [[nodiscard("x")]] C(int); C(long); [[nodiscard]] int operator+(int); [[nodiscard]] int operator[](int); [[nodiscard]] bool operator==(int); [[nodiscard]] operator int(); int m; [[nodiscard]] C &operator=(int); [[nodiscard]] int operator()(); [[nodiscard]] C& operator++(); };
template <class X> [[nodiscard]] X tt(X); 
int redecl(); [[nodiscard]] int redecl(); 
void z(C x, int i, C *q) {
  f(); g(); h(); h2(); h3();
  t(); r(); e(); tr(); tp(); p(); c();
  C(); C(1); C(1l); C{}; T(); T{}; R{}; new C; static_cast<C>(1); (C)1;
  x + 1; x[1]; x == 1; (int)x; x = 1; x(); ++x; static_cast<int>(x);
  (void)f(); static_cast<void>(f());
  (f()); f(), i; i, f(); i ? f() : g(); i ? f() : 1; i && f(); !f(); f() + 1; -f(); f() == 2; f().~decltype(f())();
  tt(1); redecl(); for (f(); i; f()) f(); if (f(); i) f(); ({ f(); }); ({ f(); i; });
  C().m; q->m; x.m; t().operator int(); *q; &x; i; 1; "s"; i + 1; i == 1; i = 1; nullptr; sizeof(f()); [] {}; x.m == 1; i, 1; 
  decltype(f()) y = 1; switch (i) { case 1: f(); default: f(); } do f(); while (i); while (i) f(); 
}
auto l = [](auto a) { f(); tt(a); a.f(); }; 
template <class Q> void tz(Q q) { f(); tt(q); q; q == q; q + q; } template void tz(int);
int main() { z(C(), 1, 0); }
