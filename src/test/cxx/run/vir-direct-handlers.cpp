/* cxx-run-flags: -fexceptions */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference
   differently */
/* the direct VIR builder's throw-expressions and handlers: types chosen by
   the selector, nested try blocks with objects between them, rethrow, catch
   by value, reference and pointer, and a throwing exception initializer */
extern "C" int printf(const char *, ...);

struct Noisy {
    int id;
    Noisy(int i) : id(i) { printf("make %d\n", id); }
    ~Noisy() { printf("drop %d\n", id); }
};

struct Base {
    int v;
    Base(int v) : v(v) {}
    Base(const Base &o) : v(o.v + 1) { printf("copy %d\n", v); }
    virtual ~Base() { printf("end %d\n", v); }
};
struct Derived : Base {
    Derived(int v) : Base(v) {}
};

static int fails() { throw 7L; }
struct Late {
    int v;
    Late() : v(fails()) {}
};

__attribute__((noinline)) static void raise(int which)
{
    Noisy n(100 + which);
    static int value = 5;
    switch (which) {
    case 0:
        throw 1;
    case 1:
        throw Derived(10);
    case 2:
        throw &value;
    case 3:
        throw "text";
    case 4:
        throw Late();
    case 5:
        throw 2.5;
    }
}

static void nested(int which)
{
    Noisy a(1);
    try {
        Noisy b(2);
        try {
            Noisy c(3);
            raise(which);
            printf("returned\n");
        } catch (int i) {
            printf("int %d\n", i);
        } catch (Base b) {
            printf("base %d\n", b.v);
        }
        printf("after inner\n");
    } catch (int *p) {
        printf("pointer %d\n", *p);
    } catch (const char *s) {
        printf("string %s\n", s);
    } catch (long l) {
        printf("long %ld\n", l);
    }
    printf("after outer\n");
}

static void again()
{
    try {
        try {
            raise(1);
        } catch (const Base &b) {
            Noisy h(4);
            printf("first %d\n", b.v);
            throw;
        }
    } catch (Derived &d) {
        printf("second %d\n", d.v);
    }
}

int main()
{
    for (int i = 0; i < 7; i++) {
        try {
            nested(i);
        } catch (...) {
            printf("other\n");
        }
    }
    again();
    return 0;
}
