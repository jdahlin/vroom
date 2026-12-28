/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* braces, designators, incomplete enumerations, block-scope defaults, and
   what stays known of an ill-formed declaration */
namespace n1
{
int i = {{1}}; int j{{1}}; int k({1}); int l({{1}}); int m = {{{1}}};
}

namespace n2
{
struct D { int n; }; D d = {{1}}; D e = {.n = {0}}; D f = {.n = {{0}}};
}

namespace n3
{
void f(int); void f(const char *, int = 0); void g() { f({{1}}); f({1}); }
}

namespace n4
{
struct I { explicit operator int() const; }; int *p = new int[I()];
}

namespace n5
{
struct I { operator int() const; operator long() const; }; int *p = new int[I()];
}

namespace n6
{
struct I; int *p = new int[*(I*)0];
}

namespace n7
{
int *p = new int[]{1,2}; int *q = new int[]; char *c = new char[]{"abc"}; int *r = new int[](1,2,3); int *s = new int[]{};
}

namespace n8
{
void f() { int l = 0; void g(int a, int b = l); g(1); }
}

namespace n9
{
enum E { a, b = sizeof(E) };
}

namespace n10
{
enum E { a, b = (E)1 };
}

namespace n11
{
struct B {}; struct D : B {}; void f(D &d, const D &c) { d.~B(); d.B::~B(); c.~B(); } struct V : virtual B {}; void g(V &v) { v.~B(); }
}

namespace n12
{
enum E { a = E() };
}

namespace n13
{
struct C { int y = 1; union { int a; short b; }; int x = 1; }; C c1 = {.x = 3, .a = 1}; C c2 = {.a = 3, .y = 1};
}

namespace n14
{
struct A { int x, y; }; struct C { int y, x; }; template<typename T, typename U> void h(decltype(T{.y = 1, .x = 2}) = {}) = delete; template<typename T, typename U> void h(decltype(U{.y = 1, .x = 2}) = {}); void i() { h<A, C>(); }
}

namespace n15
{
struct A { int x, y; }; struct B { A a; }; union U { int a, b; };
int arr[3] = {[1] = 5};
B b = {.a.x = 0};
A a2 = { .x = 1, 2 };
A a3 = { 1, .y = 2 };
B b2 = {.a = 1};
B b3 = {.a = 1, 2};
U u = {.a = 1, .b = 2};
int arr2[3] = {[1] = 5, [2] = 6};
int arr3[3] = {1, [2] = 6};
int f(A); int k = f({.x = 1, 2});
template <class T> auto h(T) -> decltype(T{.x = 1, 2}, 1); template <class T> auto m(T) -> decltype(T{.a = 1}, 1);
int z = h(a2); int z2 = m(b);
int n(B); int z3 = n({.a = 1}); int z4 = n({.a.x = 1});
int o(U); int z5 = o({.a = 1, .b = 2});
struct AA { int a[2]; }; AA aa = {.a[1] = 1}; AA ab = {.a = {[0] = 1, 2}}; AA ac = {.a = 1};
}

namespace n16
{
struct A { int x, y; }; struct B { A a; }; union U { int a, b; };
int n(B); int z3 = n({.a = 1});
int m(B); int m(int *, int); int z4 = m({.a = 1});
int o(U); int z5 = o({.a = 1, .b = 2});
int p(U); int p(int *, int); int z6 = p({.a = 1, .b = 2});
int q(A); int z7 = q({.x = 1, .x = 2});
}

namespace n17
{
enum E { a = nope, b, c = a };
int z = a;
int y[b];
int f(nope);
int g = f(1);
template <class T> void f4(T, int = nope);
template <class... T> using U = int;
using g1 = nope;
g1 k;
typedef short v12i16 __attribute((vector_size(24)));
typedef float v6 __attribute((vector_size(32)));
v12i16 v = (v12i16)(v6){1, 2};
typedef int v3 __attribute((vector_size(5)));
v3 w = 1;
void h()
{
    f4(1);
}
}


/* [expr.new]/6: a bound of class type */
struct Bound {
    int n;
    constexpr operator int() const
    {
        return n;
    }
};
constexpr int last(int k)
{
    int *given = new int[Bound{2}]{4, k};
    int found = given[1];
    delete[] given;
    return found;
}
static_assert(last(3) == 3);
