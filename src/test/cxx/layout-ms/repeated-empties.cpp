/* [msvc.layout.base] an empty base or member of a type that is already there: a byte more between a
   subobject that ends with a zero-sized object and one that leads with one (clang's
   layoutNonVirtualBase); sizes measured on cl.exe 19.52 and checked against clang. */
struct E {};
struct F : E {};
struct N { int n; };
struct A : E { E e; int x; };
struct B : E, F { int y; };
struct C { E e; F f; };
struct M2 : F, E { int y; };
struct M4 : E, N, F { int k; };
struct M5 : N, F, E { int k; };
struct s_tag {};
struct m_tag : s_tag {};
struct a_s : s_tag {};
struct a_m : a_s, m_tag {};
struct h_tag : m_tag {};
struct a_h : a_m, h_tag {};

// LAYOUT: record E 1 1
// LAYOUT: record F 1 1
// LAYOUT: record N 4 4
// LAYOUT: field N n 0
// LAYOUT: record A 8 4
// LAYOUT: field A e 0
// LAYOUT: field A x 4
// LAYOUT: record B 8 4
// LAYOUT: field B y 4
// LAYOUT: record C 2 1
// LAYOUT: field C e 0
// LAYOUT: field C f 1
// LAYOUT: record M2 8 4
// LAYOUT: field M2 y 4
// LAYOUT: record M4 8 4
// LAYOUT: field M4 base:N 0
// LAYOUT: field M4 k 4
// LAYOUT: record M5 12 4
// LAYOUT: field M5 base:N 0
// LAYOUT: field M5 k 8
// LAYOUT: record s_tag 1 1
// LAYOUT: record m_tag 1 1
// LAYOUT: record a_s 1 1
// LAYOUT: record a_m 1 1
// LAYOUT: record h_tag 1 1
// LAYOUT: record a_h 2 1
