/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* What sema2's rules choose without its being written, recorded in the
   model for constant evaluation and lowering: the deallocation function of
   a virtual destructor ([class.dtor]/16) and of a new-expression whose
   initialization throws ([expr.new]/28), and a class's default constructor
   ([class.default.ctor]/1) with its default arguments. */
using size = decltype(sizeof 0);
extern "C" void *malloc(size);
extern "C" void free(void *);

int freed = 0;

struct Sized {
    virtual ~Sized() {}
    void *operator new(size n) { return malloc(n); }
    void operator delete(void *p, size n) { freed = n == sizeof(Sized) ? 1 : 2; free(p); }
};
struct Larger : Sized { long pad[2]; };
struct Defaulted {
    virtual ~Defaulted() = default;
    void *operator new(size n) { return malloc(n); }
    void operator delete(void *p) { freed = 3; free(p); }
};
template <class T> struct Pool {
    void *operator new(size n) { return malloc(n); }
    void operator delete(void *p) { freed = 10 + sizeof(T); free(p); }
};
struct Pooled : Pool<int> { virtual ~Pooled(); };
Pooled::~Pooled() = default;
struct Implicit : Pooled {};
/* (its virtual table, and so its destructor, is defined with its key
   function: no object of it is made) */
struct Key : Pool<char> { virtual void f(); virtual ~Key() = default; };
void Key::f() {}
template <class T> struct Instantiated {
    virtual ~Instantiated() {}
    void *operator new(size n) { return malloc(n); }
    void operator delete(void *p) { freed = 20 + sizeof(T); free(p); }
};

struct Thrower {
    Thrower(int) { throw 1; }
    void *operator new(size n) { return malloc(n); }
    void operator delete(void *p, size n) { freed = 30 + (n == sizeof(Thrower)); free(p); }
};
struct Placed {
    Placed() { throw 1; }
    void *operator new(size n, int, long) { return malloc(n); }
    void operator delete(void *p, int a, long b) { freed = a + b; free(p); }
};

int next = 0;
struct Counted { int v; Counted(int a = ++next, int b = 10) : v(a * b) {} };
struct Template { int v; template <class T = int> Template(T t = T(5)) : v(t) {} };
struct Holder { Counted a, b[2]; Template t; };

struct K { int v; constexpr K(int a = 4, int b = 3) : v(a * b) {} };
struct KT { int v; template <class T = int> constexpr KT(T t = T(6)) : v(t) {} };
struct KH { K k[2]; KT t; int n = 1; };
struct KU { K k; KT t; constexpr KU() {} };
constexpr KH kh{};
constexpr KU ku;
static_assert(kh.k[1].v == 12 && kh.t.v == 6 && kh.n == 1);
static_assert(ku.k.v == 12 && ku.t.v == 6);

int main()
{
    Sized *s = new Larger;
    delete s;
    if (freed != 2)
        return 1;
    delete new Defaulted;
    if (freed != 3)
        return 2;
    Pooled *p = new Implicit;
    delete p;
    if (freed != 10 + sizeof(int))
        return 3;
    delete new Instantiated<short>;
    if (freed != 22)
        return 4;
    try { new Thrower(1); } catch (int) { freed += 100; }
    if (freed != 131)
        return 5;
    try { new (30, 12L) Placed; } catch (int) { freed += 100; }
    if (freed != 142)
        return 6;
    Holder h;
    if (h.a.v != 10 || h.b[1].v != 30 || h.t.v != 5)
        return 7;
    Holder *n = new Holder[2];
    if (n[1].a.v != 70 || n[1].b[1].v != 90 || n[1].t.v != 5)
        return 8;
    delete[] n;
    return 0;
}
