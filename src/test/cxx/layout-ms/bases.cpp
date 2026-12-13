/* Non-virtual single and multiple inheritance of non-empty bases, and a
   single empty base.  The base takes its whole size, tail padding included
   (clang's -fdump-record-layouts for x86_64-pc-windows-msvc, cl 19.52). */
struct A { int a; char c; };
struct B : A { char d; };
struct E {};
struct C : E { int x; };
struct N : E {};
struct F : A { E e; };
struct I { char c; };
struct J : I { int x; };
struct K : I { char y; };
struct L : K { char z; };
struct Q : A, I { char w; };
// LAYOUT: record A 8 4
// LAYOUT: field A a 0
// LAYOUT: field A c 4
// LAYOUT: record B 12 4
// LAYOUT: field B base:A 0
// LAYOUT: field B d 8
// LAYOUT: record E 1 1
// LAYOUT: record C 4 4
// LAYOUT: field C x 0
// LAYOUT: record N 1 1
// LAYOUT: record F 12 4
// LAYOUT: field F base:A 0
// LAYOUT: field F e 8
// LAYOUT: record I 1 1
// LAYOUT: field I c 0
// LAYOUT: record J 8 4
// LAYOUT: field J base:I 0
// LAYOUT: field J x 4
// LAYOUT: record K 2 1
// LAYOUT: field K base:I 0
// LAYOUT: field K y 1
// LAYOUT: record L 3 1
// LAYOUT: field L base:K 0
// LAYOUT: field L z 2
// LAYOUT: record Q 12 4
// LAYOUT: field Q base:A 0
// LAYOUT: field Q base:I 8
// LAYOUT: field Q w 9

/* Several empty bases, an empty base beside a vptr, and polymorphic bases
   (clang's -fdump-record-layouts for x86_64-pc-windows-msvc). */
struct E2 {};
struct EF : E, E2 { int x; };
struct G1 { int a; };
struct EV : E { virtual void f(); };
struct EEV : E, E2 { virtual void f(); };
struct PV : G1 { virtual void f(); };
// LAYOUT: record E2 1 1
// LAYOUT: record EF 8 4
// LAYOUT: field EF x 4
// LAYOUT: record G1 4 4
// LAYOUT: field G1 a 0
// LAYOUT: record EV 8 8
// LAYOUT: record EEV 16 8
// LAYOUT: record PV 16 8
// LAYOUT: field PV base:G1 8
