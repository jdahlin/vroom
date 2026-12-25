/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.life]: what is done with an object that has been deleted, or whose
   lifetime has ended */
struct X { int n; constexpr void f() {} constexpr ~X() {} };
constexpr int a1() { int *p = new int(1); delete p; *p = 1; return 1; }
constexpr int a2() { int *p = new int(1); delete p; return *p; }
constexpr int a3() { X *p = new X; delete p; p->f(); return 1; }
constexpr int a4() { X *p = new X; delete p; p->~X(); return 1; }
constexpr int a5() { X *p = new X; delete p; return p->n; }
constexpr int a6() { int *p = new int(1); delete p; delete p; return 1; }
constexpr int a7() { X *p = new X; X &r = *p; delete p; X c = r; return 1; }
constexpr int a8() { X *p = new X; delete p; return &p->n != nullptr; }
constexpr int a9() { int *p = new int(1); int &r = *p; delete p; r++; return 1; }
constexpr int b1() { int *p = nullptr; { int n = 1; p = &n; } return *p; }
constexpr int b2() { X *p = nullptr; { X n; p = &n; } p->f(); return 1; }
constexpr int b3() { X *p = nullptr; { X n; p = &n; } p->~X(); return 1; }
constexpr int b4() { int *p = nullptr; { int n = 1; p = &n; } *p = 1; return 1; }
static_assert(a1());
static_assert(a2());
static_assert(a3());
static_assert(a4());
static_assert(a5());
static_assert(a6());
static_assert(a7());
static_assert(a8());
static_assert(a9());
static_assert(b1());
static_assert(b2());
static_assert(b3());
static_assert(b4());
