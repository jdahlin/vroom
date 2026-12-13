/* [msvc.layout.base] a base class that has bytes may repeat in the hierarchy: its subobjects follow each
   other (numbers measured on cl.exe 19.52, clang agrees). */
struct B { int v; };
struct L : B {};
struct R : B { int r; };
struct D : L, R {};
struct T { int t; };
struct U : T { int u; };
struct W : T { int w; };
struct X : U, W { int x; };

// LAYOUT: record B 4 4
// LAYOUT: field B v 0
// LAYOUT: record L 4 4
// LAYOUT: field L base:B 0
// LAYOUT: record R 8 4
// LAYOUT: field R base:B 0
// LAYOUT: field R r 4
// LAYOUT: record D 12 4
// LAYOUT: field D base:L 0
// LAYOUT: field D base:R 4
// LAYOUT: record T 4 4
// LAYOUT: field T t 0
// LAYOUT: record U 8 4
// LAYOUT: field U base:T 0
// LAYOUT: field U u 4
// LAYOUT: record W 8 4
// LAYOUT: field W base:T 0
// LAYOUT: field W w 4
// LAYOUT: record X 20 4
// LAYOUT: field X base:U 0
// LAYOUT: field X base:W 8
// LAYOUT: field X x 16
