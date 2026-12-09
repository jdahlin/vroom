/* [class.temporary]/6: several temporaries bound to reference members in a
   static's braced initializer, each in its own object of static storage,
   one with a destructor, and a nested aggregate's */
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);
struct D {
    int v;
    ~D() { printf("~D %d\n", v); }
};
struct Inner { const int &i; };
struct A { int &&a; const D &d; Inner in; long &&b; };
static int f(int x) { return x + 40; }
A a1{f(1), D{f(2)}, {f(3)}, f(4)};
static void clobber() { volatile int x[64]; for (int i = 0; i < 64; i++) x[i] = -1; }
int main()
{
    clobber();
    printf("%d %d %d %ld\n", a1.a, a1.d.v, a1.in.i, a1.b);
}
