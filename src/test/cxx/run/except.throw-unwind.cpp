/* [except.throw], [except.handle], [except.ctor]: a throw that unwinds
   through frames with destructors to a handler by type, a rethrow, a
   handler by base class.  Needs the C++ run time (hosted). */
/* cxx-run-flags: -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang -O0 with symbols (GCC_except_table, DW.ref.__gxx_personality_v0) */
extern "C" int printf(const char *, ...);

struct Noisy {
    int n;
    ~Noisy() { printf("destroy %d\n", n); }
};

struct Base { int code; };
struct Derived : Base {};

static void thrower(int k) {
    Noisy a{k};
    if (k == 1)
        throw 41;
    if (k == 2)
        throw Derived{{7}};
}

static void middle(int k) {
    Noisy b{k + 10};
    try {
        thrower(k);
    } catch (int v) {
        printf("rethrow %d\n", v);
        throw;
    }
}

int main() {
    for (int k = 0; k < 3; k++) {
        try {
            middle(k);
            printf("returned %d\n", k);
        } catch (const Base &b) {
            printf("base %d\n", b.code);
        } catch (int v) {
            printf("int %d\n", v);
        }
    }
    return 0;
}
