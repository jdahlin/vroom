//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [except.ctor]/3: "If the initialization of an element ... exits via an exception, the elements already
// initialized are destroyed": local, member, static, temporary and new'd arrays, their default arguments'
// temporaries ([class.temporary]/4) and the storage of a new[] ([expr.new]/25).  Every construction and
// destruction and the order of them is hashed; EXPECTED is clang++'s.
typedef decltype(sizeof 0) size_t;
extern "C" int printf(const char *, ...);
extern "C" void *malloc(size_t);
extern "C" void free(void *);

static unsigned long long hash = 1469598103934665603ull;
static void note(int k) { hash = (hash ^ (unsigned)k) * 1099511628211ull; }
static int next_id, throw_at = -1, live, leaked;

struct H {
    int id;
    H() : id(next_id++) { enter(); }
    H(int v) : id(v) { next_id++; enter(); }
    H(const H &o) : id(o.id + 100) { ++live; note(1000 + id); }
    void enter()
    {
        if (next_id - 1 == throw_at) {
            note(2000 + id);
            throw id;
        }
        ++live;
        note(3000 + id);
    }
    ~H() { --live; note(4000 + id); }
};
void *operator new[](size_t n) { note((int)n); return malloc(n); }
void operator delete[](void *p) noexcept { note(5); free(p); }
void operator delete[](void *p, size_t n) noexcept { note((int)n); free(p); }
struct P {
    H h;
    static void *operator new[](size_t n) { note(6); return malloc(n); }
    static void operator delete[](void *p, size_t n) { note((int)n); free(p); }
};

template <class F> static void run(F f)
{
    for (int k = 0; k < 8; k++) {
        next_id = 0;
        throw_at = k;
        live = 0;
        note(k);
        try {
            f();
        } catch (int) {
            note(7);
        }
        leaked += live != 0;
    }
}

struct M { H a[3]; H b; M() {} };
struct N { H a[2][2]; };
struct B { H x; H a[3]; B() : x(), a{} {} };
struct S { H a[2][2]; S() : a{{1, 2}, {3, 4}} {} };
struct T { H a[2]; H b[2]; };
struct D { H a[2] = {H(5), H(6)}; H c; };
static H make(int v) { return H(v); }
struct G { H g; H h; G() : g(make(9)) {} };
struct Dflt { Dflt(const H &t = H(50)) { note(8); } ~Dflt() { note(9); } };
int main()
{
    run([] { H a[4]; H z; });
    run([] { H a[4]{}; H z; });
    run([] { H a[2][2]; H z; });
    run([] { H a[4]{7, 8}; H z; });
    run([] { H *p = new H[4]; H *q = new H; delete q; delete[] p; });
    run([] { M m; H z; });
    run([] { N n; H z; });
    run([] { B b; H z; });
    run([] { using A = H[3]; (void)A{}; H z; });
    run([] { using A = H[3]; const A &r = A{1, 2, 3}; H z; });
    run([] { S s; H z; });
    run([] { T t; T u(t); H z; });
    run([] { D d; H z; });
    run([] { G d; H z; });
    run([] { Dflt a[3]; H z; });
    run([] { delete[] new H[3]; H z; });
    run([] { int k = 3; delete[] new H[k](); H z; });
    run([] { delete[] new P[3]; });
    run([] { delete[] new Dflt[3]; H z; });
    run([] { static H s[3]; H z; });
    printf("%llu leaked %d\n", hash, leaked);
#ifdef __APPLE__ // its cookies are 16 bytes: other sizes noted
    return !(hash == 6652586825955307458ull && leaked == 2);
#else
    return !(hash == 3592730288607640906ull && leaked == 2);
#endif
}
