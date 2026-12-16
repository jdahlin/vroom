/* An array of empty classes is an empty subobject that ends its class, so
   clang moves D's next base apart (x at 3, size 4). */
struct E {};
struct B { char b; };
struct A : B { E e[1]; };
struct D : A, E { char x; };
// LAYOUT: record E 1 1
// LAYOUT: record B 1 1
// LAYOUT: field B b 0
// LAYOUT: record A 2 1
// LAYOUT: field A base:B 0
// LAYOUT: field A e 1
// LAYOUT: record D 4 1
// LAYOUT: field D base:A 0
// LAYOUT: field D x 3
