/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.life]/9: an object whose lifetime ended before its scope does */
typedef int I;
struct A { int n = 0; constexpr A() {} constexpr ~A() {} };
struct B { int n = 0; };
union U { int a; A b; constexpr U() : a(1) {} constexpr ~U() {} };
constexpr int f1() { A a; a.~A(); return 0; }
static_assert(f1() == 0);
constexpr int f2() { B a; a.~B(); return 0; }
static_assert(f2() == 0);
constexpr int f3(A a) { a.~A(); return 0; }
static_assert(f3(A()) == 0);
constexpr int f4() { int a[2] = {}; a[0].~I(); return 0; }
static_assert(f4() == 0);
constexpr int f5() { struct { int n = 1; } s; s.n.~I(); return 0; }
static_assert(f5() == 0);
constexpr int f6() { int n = 1; for (int i = 0; i < 2; i++) { int k = 1; k.~I(); } return 0; }
static_assert(f6() == 0);
constexpr int f7() { int n = 1; n.~I(); n = 2; return n; }
static_assert(f7() == 2);
constexpr int f8() { U u; u.a.~I(); return 0; }
static_assert(f8() == 0);
constexpr int f9() { int n = 1; int &r = n; r.~I(); n = 1; return 0; }
static_assert(f9() == 0);
constexpr int f10() { struct { A x; } s; s.x.~A(); return 0; }
static_assert(f10() == 0);
constexpr int f11() { A a[2]; a[1].~A(); return 0; }
static_assert(f11() == 0);
constexpr int f12() { int n = 1; n.~I(); if (true) return 3; }
static_assert(f12() == 3);
constexpr int f13() { int n; n.~I(); return 0; }
static_assert(f13() == 0);
