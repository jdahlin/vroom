/* [basic.lookup.unqual], [basic.lookup.qual]/1, [expr.type.conv]: names
   the parser found for sema2 (SyntaxFact::GlobalNamespace, Call), and
   ones like them that another scope declares. */
namespace lib
{
inline namespace v1
{
inline int f() { return 1; }
struct T {
    int v = 10;
};
} // namespace v1
} // namespace lib
namespace other
{
inline int f() { return 2; }
struct T {
    int v = 20;
};
} // namespace other
namespace alias = lib;

namespace outer
{
static int global_one() { return lib::f(); }
namespace lib
{
static int f() { return 3; }
} // namespace lib
static int nested_one() { return lib::f() * 10 + ::lib::f(); }
} // namespace outer

static int by_alias()
{
    int a = alias::f();
    namespace alias = other;
    return a * 10 + alias::f();
}
static int by_local_class()
{
    int lib = 5; /* hides no namespace before :: */
    struct other {
        static int f() { return 4; }
    };
    return other::f() * 100 + lib::f() * 10 + lib;
}

struct Base {
    struct lib {
        static int f() { return 6; }
    };
};
struct Derived : Base {
    int g() { return lib::f(); }
};
template <class B> struct Dependent : B {
    int g() { return lib::f(); }
    int h() { return B::lib::f(); }
};

namespace directive
{
using namespace other;
static int f_of(int x) { return x + f(); }
} // namespace directive

/* a function, or a type, of one name */
static int twice(int x) { return x * 2; }
struct Number {
    int v;
    Number(int x) : v(x + 1) {}
};
struct Uses {
    typedef Number twice_type;
    int member(int x) { return x + 100; }
    int go() { return member(1) + twice_type(1).v + ::twice(3); }
};
static int shadowed()
{
    int before = twice(5);
    struct twice {
        int v;
        twice(int x) : v(x) {}
    };
    return before * 10 + twice(7).v;
}
struct stat {
    int v = 9;
};
static int stat(int x) { return x; }
template <class F> static int call(F f) { return f(8) + twice(1); }

/* friends found by their arguments alone, then declared */
struct Hides {
    int v;
    friend int peek(const Hides &h) { return h.v; }
    friend bool operator==(const Hides &a, const Hides &b)
    {
        return a.v == b.v;
    }
    friend int late(Hides);
};
struct Hides2 {
    int v;
    friend int peek(const Hides2 &h) { return h.v + 1; }
    friend bool operator==(const Hides2 &a, const Hides2 &b)
    {
        return a.v != b.v;
    }
};
int late(Hides h) { return h.v + 30; }

int main()
{
    if (outer::global_one() != 1 || outer::nested_one() != 31)
        return 1;
    if (by_alias() != 12 || by_local_class() != 415)
        return 2;
    if (Derived().g() != 6 || Dependent<Base>().g() != 1 ||
        Dependent<Base>().h() != 6)
        return 3;
    if (directive::f_of(1) != 3 || lib::T().v + other::T().v != 30)
        return 4;
    if (Uses().go() != 101 + 2 + 6 || shadowed() != 107)
        return 5;
    struct stat s;
    if (stat(s.v) != 9 || call([](int x) { return x; }) != 10)
        return 6;
    if (peek(Hides{4}) != 4 || peek(Hides2{4}) != 5 || late(Hides{1}) != 31)
        return 7;
    if (!(Hides{1} == Hides{1}) || Hides2{1} == Hides2{1})
        return 8;
    return 0;
}
