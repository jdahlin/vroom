//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
/* sema2: [abi:class-types]: class layouts (ClassLayout), each size and
   alignment clang's for x86-64 and arm64 Linux: padding, an empty base,
   a base's tail padding reused unless it is a POD for layout, bit-fields,
   a virtual table pointer, a union, an empty member, arrays, two empty
   bases, class template specializations */
struct Empty {};
struct E2 {};
struct A {
    char c;
    int i;
};
struct B : Empty {
    int x;
};
struct C : A {
    char d;
};
struct Pod {
    int a;
    char b;
};
struct D : Pod {
    char e;
};
struct NonPod {
    int a;
    char b;
    NonPod() {}
};
struct F : NonPod {
    char e;
};
struct Bits {
    unsigned a : 3;
    unsigned b : 7;
    unsigned char c : 4;
    int d : 20;
};
struct V {
    virtual int f() { return 1; }
    int x;
};
struct W : V {
    char y;
};
union U {
    char c;
    double d;
    int i;
};
struct M {
    Empty e;
    int x;
};
struct Arr {
    short s[3];
    char c;
};
struct Both : Empty, E2 {
    char z;
};
template <class T> struct T1 {
    T a;
    char b;
};

int main()
{
    int wrong = 0;
    wrong += sizeof(A) != 8;
    wrong += sizeof(B) != 4;
    wrong += sizeof(C) != 12;
    wrong += sizeof(D) != 12;
    wrong += sizeof(F) != 8;
    wrong += sizeof(Bits) != 8;
    wrong += sizeof(V) != 16;
    wrong += sizeof(W) != 16;
    wrong += sizeof(U) != 8;
    wrong += sizeof(M) != 8;
    wrong += sizeof(Arr) != 8;
    wrong += sizeof(Both) != 1;
    wrong += sizeof(T1<double>) != 16;
    wrong += alignof(U) != 8;
    wrong += alignof(W) != 8;
    wrong += sizeof(T1<char>) != 2;
    wrong += sizeof(Empty) != 1;
    Bits bits;
    bits.a = 5;
    bits.b = 100;
    bits.c = 9;
    bits.d = -1000;
    wrong += bits.a != 5 || bits.b != 100 || bits.c != 9 || bits.d != -1000;
    F f;
    f.b = 3;
    f.e = 4;
    wrong += f.b != 3 || f.e != 4;
    return wrong;
}
