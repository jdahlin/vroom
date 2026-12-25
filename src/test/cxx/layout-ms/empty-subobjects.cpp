/* the sizes src/test/cxx/run/empty-subobjects.cpp checks as Itanium's, as the Microsoft ABI gives them
   (B 8, G 4, H 1 by cl.exe and clang for MSVC) */
struct E {};
static_assert(sizeof(E) == 1 && alignof(E) == 1);
struct F : E {};
static_assert(sizeof(F) == 1 && alignof(F) == 1);
struct A : E {
    E e;
    int x;
};
static_assert(sizeof(A) == 8 && alignof(A) == 4);
static_assert(__builtin_offsetof(A, e) == 0);
static_assert(__builtin_offsetof(A, x) == 4);
struct B : E, F {
    int y;
};
static_assert(sizeof(B) == 8 && alignof(B) == 4);
static_assert(__builtin_offsetof(B, y) == 4);
struct C {
    E e;
    F f;
};
static_assert(sizeof(C) == 2 && alignof(C) == 1);
static_assert(__builtin_offsetof(C, e) == 0);
static_assert(__builtin_offsetof(C, f) == 1);
struct G : E {
    E a[3];
    char c;
};
static_assert(sizeof(G) == 4 && alignof(G) == 1);
static_assert(__builtin_offsetof(G, a) == 0);
static_assert(__builtin_offsetof(G, c) == 3);
struct H : F {
    E e;
};
static_assert(sizeof(H) == 1 && alignof(H) == 1);
static_assert(__builtin_offsetof(H, e) == 0);
/* libc++'s __max_align_impl: empty bases with alignment attributes, no members */
struct alignas(8) AlignedE8 {};
static_assert(sizeof(AlignedE8) == 8 && alignof(AlignedE8) == 8);
struct alignas(8) AlignedF8 {};
static_assert(sizeof(AlignedF8) == 8 && alignof(AlignedF8) == 8);
struct alignas(16) AlignedG16 {};
static_assert(sizeof(AlignedG16) == 16 && alignof(AlignedG16) == 16);
struct AlignedBases2 : AlignedE8, AlignedF8 {};
static_assert(sizeof(AlignedBases2) == 8 && alignof(AlignedBases2) == 8);
struct AlignedBases3 : AlignedE8, AlignedF8, AlignedG16 {};
static_assert(sizeof(AlignedBases3) == 16 && alignof(AlignedBases3) == 16);
