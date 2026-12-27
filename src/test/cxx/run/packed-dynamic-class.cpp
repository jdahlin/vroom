/* [ext:gnu_attributes] [impl.clang]: a packed class's virtual table pointer has the alignment 1, its
   own or that of its virtual bases; its bases keep theirs */
extern "C" int printf(const char *, ...);

struct plain { char a; };
struct __attribute__((packed)) of_virtual : virtual plain { char c; };
struct __attribute__((packed)) dynamic
{
    virtual int f() { return c; }
    char c;
};
struct __attribute__((packed)) derived : dynamic
{
    int f() override { return c + d; }
    char d;
};
struct __attribute__((packed)) virtually : virtual dynamic
{
    int f() override { return c * d; }
    char d;
};
struct aligned
{
    int a;
    virtual int g() { return a; }
};
struct __attribute__((packed)) of_aligned : aligned
{
    int g() override { return a + d; }
    char d;
};
struct member { char k; dynamic d; };

#define SHOW(T) printf(#T " %zu %zu\n", sizeof(T), alignof(T))
__attribute__((noinline)) int f(dynamic &x) { return x.f(); }
__attribute__((noinline)) int g(aligned &x) { return x.g(); }

int main()
{
    SHOW(of_virtual);
    SHOW(dynamic);
    SHOW(derived);
    SHOW(virtually);
    SHOW(of_aligned);
    SHOW(member);
    of_virtual v;
    v.a = 1;
    v.c = 2;
    derived d;
    d.c = 3;
    d.d = 4;
    virtually w;
    w.c = 5;
    w.d = 6;
    of_aligned a;
    a.a = 7;
    a.d = 8;
    member m;
    m.d.c = 9;
    printf("%d %d %d %d %d %d\n", static_cast<plain &>(v).a, v.c, f(d), f(w), g(a), f(m.d));
}
