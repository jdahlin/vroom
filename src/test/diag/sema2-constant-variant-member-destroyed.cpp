/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.life], [class.union]/6: a variant member that is destroyed and made
   again, or whose union ends after it; valid, no output */
struct V { int n; constexpr ~V() { n = 0; } }; union UV { V a; constexpr UV() : a() {} constexpr ~UV() {} };
constexpr bool t6() { UV u; u.a.n = 3; u.a.~V(); u.a.n = 4; u.a.~V(); return true; }
static_assert(t6());
struct Y { char *p; virtual constexpr ~Y() { *p++ = 'Y'; } }; struct Z : Y { constexpr ~Z() override { *p++ = 'Z'; } };
union VU { constexpr VU() : z() {} constexpr ~VU() {} Z z; };
constexpr bool t7(int m) { char b[4] = {}; VU v; v.z.p = b; if (m == 0) v.z.~Z(); else if (m == 1) ((Y&)v.z).~Y(); else ((Y&)v.z).Y::~Y(); return b[0] == (m == 2 ? 'Y' : 'Z'); }
static_assert(t7(0)); static_assert(t7(1)); static_assert(t7(2));
