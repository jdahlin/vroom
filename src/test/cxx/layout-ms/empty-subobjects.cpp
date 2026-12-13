/* the sizes src/test/cxx/run/empty-subobjects.cpp checks as Itanium's, as the Microsoft ABI gives them
   (B 8, G 4, H 1 by cl.exe and clang for MSVC; bench/msvc-run-known.txt) */
struct E {};
// LAYOUT: record E 1 1
struct F : E {};
// LAYOUT: record F 1 1
struct A : E {
    E e;
    int x;
};
// LAYOUT: record A 8 4
// LAYOUT: field A e 0
// LAYOUT: field A x 4
struct B : E, F {
    int y;
};
// LAYOUT: record B 8 4
// LAYOUT: field B y 4
struct C {
    E e;
    F f;
};
// LAYOUT: record C 2 1
// LAYOUT: field C e 0
// LAYOUT: field C f 1
struct G : E {
    E a[3];
    char c;
};
// LAYOUT: record G 4 1
// LAYOUT: field G a 0
// LAYOUT: field G c 3
struct H : F {
    E e;
};
// LAYOUT: record H 1 1
// LAYOUT: field H e 0
/* libc++'s __max_align_impl: empty bases with alignment attributes, no members */
struct alignas(8) AlignedE8 {};
// LAYOUT: record AlignedE8 8 8
struct alignas(8) AlignedF8 {};
// LAYOUT: record AlignedF8 8 8
struct alignas(16) AlignedG16 {};
// LAYOUT: record AlignedG16 16 16
struct AlignedBases2 : AlignedE8, AlignedF8 {};
// LAYOUT: record AlignedBases2 8 8
struct AlignedBases3 : AlignedE8, AlignedF8, AlignedG16 {};
// LAYOUT: record AlignedBases3 16 16
