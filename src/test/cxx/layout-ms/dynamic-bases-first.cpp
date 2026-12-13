/* [msvc.layout.base] the bases with a vfptr are laid out first, in declaration order, then the
   others, then the members; numbers measured on cl.exe 19.52 and checked against clang. */
struct Emp {};
struct NP { int a; };
struct P { int b; virtual void f() {} };
struct P2 { int c; virtual void g() {} };
struct D1 : NP, P { int x; };
struct D3 : Emp, P { int x; };
struct D5 : NP, P { int x; virtual void f() {} };
struct D6 : NP, P, P2 { int x; };
struct D8 : Emp, NP, P { int x; };

// LAYOUT: record Emp 1 1
// LAYOUT: record NP 4 4
// LAYOUT: field NP a 0
// LAYOUT: record P 16 8
// LAYOUT: field P b 8
// LAYOUT: record P2 16 8
// LAYOUT: field P2 c 8
// LAYOUT: record D1 24 8
// LAYOUT: field D1 base:P 0
// LAYOUT: field D1 base:NP 16
// LAYOUT: field D1 x 20
// LAYOUT: record D3 24 8
// LAYOUT: field D3 base:P 0
// LAYOUT: field D3 x 16
// LAYOUT: record D5 24 8
// LAYOUT: field D5 base:P 0
// LAYOUT: field D5 base:NP 16
// LAYOUT: field D5 x 20
// LAYOUT: record D6 40 8
// LAYOUT: field D6 base:P 0
// LAYOUT: field D6 base:P2 16
// LAYOUT: field D6 base:NP 32
// LAYOUT: field D6 x 36
// LAYOUT: record D8 24 8
// LAYOUT: field D8 base:P 0
// LAYOUT: field D8 base:NP 16
// LAYOUT: field D8 x 20
