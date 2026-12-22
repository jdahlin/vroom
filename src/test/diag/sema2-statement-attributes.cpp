/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: assume, fallthrough and likely on statements, as clang takes them */
int g(); 
constexpr int f(int b) { [[assume(b > 0)]]; [[clang::assume(b != 3)]]; __attribute__((assume(b != 4))); return b; }
static_assert(f(2) == 2);
static_assert(f(0) == 0);
static_assert(f(3) == 3);
static_assert(f(4) == 4);
void h(int x) { [[assume(g())]]; }
void h1(int x) { [[assume(true)]] return; }
void h4(int x) { [[assume]]; }
constexpr int unknown(int *p) { [[assume(*p)]]; return 1; }
static_assert(unknown(nullptr));
template <bool cond> void f() { [[assume(cond)]]; }
template <class T> constexpr bool same_size(T v) { [[assume(v == sizeof(T))]]; return true; }
static_assert(same_size(4));
static_assert(same_size(5));
template <class T> constexpr int marked(T v) { switch (v) { case 1: [[fallthrough]]; default: v++; [[likely]] case 3: v++; } if (v > 1) [[unlikely]] return 7; return v; }
static_assert(h(1) == 7);
constexpr int ignored() { int a = 0; [[assume(a++)]]; [[assume(++a)]]; [[assume((a = 3))]]; return a; }
static_assert(ignored() == 0);
void u() { f<false>(); }
void lab(int x) { switch (x) { case 0: x++; [[fallthrough]]; foo: case 1: x++; [[fallthrough]]; bar: x++; case 2: goto foo; goto bar; } }
void a(int x) { switch (x) { case 1: x++; [[fallthrough]]; bar: x++; case 2: goto bar; } }
void b(int x) { switch (x) { case 1: x++; [[fallthrough]]; bar: x++; case 2:; } }
void c(int x) { switch (x) { case 1: x++; [[fallthrough]]; bar: case 2:; } }
void d(int x) { switch (x) { case 1: x++; [[fallthrough]]; x++; case 2:; } }
void e(int x) { switch (x) { case 1: x++; bar: [[fallthrough]]; case 2:; } }
void f(int x) { switch (x) { case 1: x++; bar: [[fallthrough]]; x++; case 2:; } }
