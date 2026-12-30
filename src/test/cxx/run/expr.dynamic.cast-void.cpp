/* [expr.dynamic.cast]/7: dynamic_cast to cv void* gives the most derived
   object, found through the offset to top (by Microsoft's ABI, the type information); a null
   pointer stays null */
extern "C" int printf(const char *, ...);

struct A {
    virtual void g() {}
    int a = 1;
};
struct B {
    virtual void f() {}
    int b = 2;
};
struct C : A, B {
};
struct V : virtual B {
    int v = 3;
};
struct D : A, V {
};

static int calls = 0;
__attribute__((noinline)) static B *pick(B *p)
{
    calls++;
    return p;
}

__attribute__((noinline)) static void *whole(B *p)
{
    return dynamic_cast<void *>(p);
}

int main()
{
    C c;
    D d;
    const B *constant = &c;
    printf("%d %d\n", whole(&c) == static_cast<void *>(&c),
           whole(&d) == static_cast<void *>(&d));
    printf("%d\n", dynamic_cast<const void *>(constant) ==
                       static_cast<const void *>(&c));
    printf("%d\n", whole(nullptr) == nullptr);
    void *p = dynamic_cast<void *>(pick(&c));
    printf("%d %d\n", p == static_cast<void *>(&c), calls);
}
