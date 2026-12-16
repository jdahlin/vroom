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
/* so does a class of zero-length arrays alone */
struct Z { char a[0]; };
struct F { E e; Z z; char c; };
struct G : F, E { char x; };
// LAYOUT: record Z 1 1
// LAYOUT: field Z a 0
// LAYOUT: record F 3 1
// LAYOUT: field F e 0
// LAYOUT: field F z 1
// LAYOUT: field F c 2
// LAYOUT: record G 5 1
// LAYOUT: field G base:F 0
// LAYOUT: field G x 4
