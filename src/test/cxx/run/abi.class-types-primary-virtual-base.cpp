//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [abi:class-types] I: a nearly empty virtual base is the primary base of
// the class and shares its virtual table pointer: sizes, offsets, calls
// through the virtual base and the vtables of classes derived from it.
// (Microsoft's: a virtual base is behind the class, which points to a table of
// where it is.)
#ifdef _WIN32
constexpr int size_b = 24, size_c = 32, size_f = 32, size_n = 24;
constexpr int a_in_b = 16, c_in_c = 16, a_in_m = 40;
#else
constexpr int size_b = 16, size_c = 16, size_f = 16, size_n = 16;
constexpr int a_in_b = 0, c_in_c = 12, a_in_m = 16;
#endif
struct A {
    virtual int f() { return 1; }
};
struct B : virtual A {
    int b = 20;
    int f() override { return 2 + b; }
};
struct C : B {
    int c = 30;
    int f() override { return 3 + c; }
};
// a class that adds virtual functions of its own after the primary base's
struct F : virtual A {
    int x = 40;
    virtual int g() { return x; }
    int f() override { return 4; }
};
// a class that does not override
struct N : virtual A {
    int n = 50;
};

// B as a secondary base: its table is the class's own, A shared with B
struct P {
    int p = 7;
    virtual int g() { return p; }
};
struct M : P, B {
    int m = 3;
    int g() override { return 8; }
};

static int call(A *a) { return a->f(); }

int main()
{
    static_assert(sizeof(B) == size_b, "B");
    static_assert(sizeof(C) == size_c, "C");
    static_assert(sizeof(F) == size_f, "F");
    static_assert(sizeof(N) == size_n, "N");
    B b;
    C c;
    F f;
    N n;
    A a;
    if (call(&a) != 1)
        return 1;
    if (call(&b) != 22)
        return 2;
    if (call(&c) != 33)
        return 3;
    if (call(&f) != 4)
        return 4;
    if (call(&n) != 1)
        return 5;
    if (f.g() != 40)
        return 6;
    A *pa = &c;
    B *pb = &c;
    if (pa->f() != 33 || pb->f() != 33)
        return 7;
    if (static_cast<A *>(pb) != pa)
        return 8;
    if (reinterpret_cast<char *>(static_cast<A *>(&b)) !=
        reinterpret_cast<char *>(&b) + a_in_b)
        return 9;
    if (b.b != 20 || c.c != 30 || c.b != 20 || n.n != 50)
        return 10;
    if (reinterpret_cast<char *>(&b.b) - reinterpret_cast<char *>(&b) != 8)
        return 11;
    if (reinterpret_cast<char *>(&c.c) - reinterpret_cast<char *>(&c) != c_in_c)
        return 12;
    M mm;
    A *am = &mm;
    B *bm = &mm;
    P *pm = &mm;
    if (am->f() != 22 || bm->f() != 22 || pm->g() != 8)
        return 13;
    if (reinterpret_cast<char *>(am) - reinterpret_cast<char *>(&mm) != a_in_m)
        return 14;
    return 0;
}
