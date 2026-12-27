//% skip when=os:darwin why=Apple's layout of a base class's tail padding and of packed classes differs
// [ext:gnu_attributes] packed on a class with bases: the bases keep their
// alignment; a field whose class is no POD for layout stays unpacked
// unless its class is packed itself (clang's layouts)

struct X { char c; };
struct A { int n; };
struct __attribute__((packed)) B : X, A {};
static_assert(alignof(B) == alignof(int), "");
struct __attribute__((packed)) E { char b; int a; };
struct __attribute__((packed)) F : E { char d; };
static_assert(sizeof(F) == 6, "");
struct t1 { protected: int a; public: int get() const { return a; } };
struct t2 { char c1; short s1; char c2; t1 v1; } __attribute__((packed));
static_assert(sizeof(t2) == 8 && alignof(t2) == 4, "");
struct PB { int b; };
struct FromB : PB {} __attribute__((packed));
struct C { char a[3]; FromB b; } __attribute__((packed));
static_assert(sizeof(C) == 7 && alignof(C) == 1, "");
int main()
{
    C c;
    c.b.b = 41;
    F f;
    f.d = 1;
    return c.b.b + f.d - 42;
}
