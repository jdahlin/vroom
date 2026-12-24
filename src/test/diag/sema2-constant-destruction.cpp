/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [expr.const]/11: a constexpr object has constant destruction, for which its
   mutable members and the temporaries bound to it have no value */
struct M { mutable int n = 0; constexpr ~M() {} };
constexpr M m1;
struct M2 { int n = 0; mutable int k = 0; };
constexpr M2 m2;
struct M3 { int *p = new int; constexpr M3() {} constexpr ~M3() { delete p; } };
constexpr M3 m3;
struct M4 { mutable int n = 0; constexpr ~M4() { if (n) throw 1; } };
constexpr M4 m4;
struct M5 { int &&r; constexpr ~M5() { r = 1; } };
constexpr M5 m5 = {3};
struct M6 { int n; constexpr ~M6() { n++; } };
constexpr M6 m6 = {3};
struct M7 { const M6 a; mutable M6 b; };
constexpr M7 m7 = {{3},{4}};
int gg; struct M8 { int &r; constexpr ~M8() { r = 3; } };
constexpr M8 m8 = {gg};
