// [class.copy.ctor], [class.copy.assign], [class.dtor], [except.spec]/8:
// implicit and defaulted special members run, throw and choose as overload
// resolution says.
/* cxx-run-flags: -std=c++20 -w -fexceptions */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference with
   local labels, clang -O0 with symbols */
extern "C" int printf(const char *, ...);

struct Throws { ~Throws() noexcept(false) { throw 1; } };
struct Implicit { Throws t; };
struct Provided { ~Provided() {} Throws t; };
struct OutOfClass { ~OutOfClass(); Throws t; };
OutOfClass::~OutOfClass() {}
struct Defaulted { Defaulted() {} ~Defaulted() noexcept(false) = default; Throws t; };
static_assert(!noexcept(Implicit()) && !noexcept(Defaulted()));
template <class T> void destroy(const char *name)
{
    try {
        T t{};
    } catch (int) {
        printf("%s\n", name);
    }
}

struct Virtual { virtual ~Virtual() { printf("Virtual\n"); } };
struct Derived : Virtual { ~Derived() = default; };
struct Logs { ~Logs() { printf("Logs\n"); } };
struct Holds : Virtual { ~Holds() = default; Logs logs; };
struct Trivial { ~Trivial() = default; int i; };
static_assert(__is_trivially_destructible(Trivial) && __is_trivially_copyable(Trivial));

// trivial constructors, defaulted, of classes that are no aggregates
struct Plain { Plain() = default; Plain(const Plain &) = default; int i; };
struct Moves { Moves(int i) : i(i) {} Moves(Moves &&) = default; Moves &operator=(Moves &&) = default; int i; };
struct MovesMember { Moves m; };

// [dcl.init]/17.6.2: no constructor of an aggregate takes a volatile object
struct Converts { int i; operator int() volatile { return 7; } };

// a source chosen by its value category and cv-qualification
struct Chooses {
    Chooses() {}
    Chooses(Chooses &) { printf("X&\n"); }
    Chooses(const Chooses &) { printf("const X&\n"); }
    Chooses(Chooses &&) { printf("X&&\n"); }
    Chooses &operator=(Chooses &) { printf("= X&\n"); return *this; }
    Chooses &operator=(const Chooses &) { printf("= const X&\n"); return *this; }
};
struct Both : Virtual { Both() {} Both(const Both &) = default; Both(Both &&) = default; Chooses c; };
struct Assigns { Chooses c; mutable Chooses m; };

int main()
{
    destroy<Implicit>("Implicit");
    destroy<Provided>("Provided");
    destroy<OutOfClass>("OutOfClass");
    destroy<Defaulted>("Defaulted");
    delete static_cast<Virtual *>(new Derived);
    delete static_cast<Virtual *>(new Holds);
    Plain a{};
    a.i = 4;
    Plain b{a};
    Plain c = {a};
    MovesMember d{5}, e{6};
    d = static_cast<MovesMember &&>(e);
    volatile Converts v;
    Converts p(v), l{v};
    printf("%d %d %d %d %d\n", b.i, c.i, d.m.i, p.i, l.i);
    Both x;
    Both y(x), z(static_cast<Both &&>(x));
    Assigns q;
    const Assigns r;
    q = q;
    q = r;
}
