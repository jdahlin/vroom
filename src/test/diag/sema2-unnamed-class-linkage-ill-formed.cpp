/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.static.data]/2, [dcl.typedef]/9: static data members of unnamed
   classes, and a typedef-name given after the linkage was asked */
typedef struct { static int x; } T;
struct N { struct { static int q; } m; };
struct { struct K { static int k; }; } outer;
template <class A> void f() {}
template <class A> void take(A);
typedef struct { enum X {}; int arr[&f<X> ? 1 : 2]; } Late;
typedef struct { void test() { take(this); } } Methods;
typedef struct { int a; } Fine;
void use() { take(Fine()); }

/* [basic.lookup.qual]/6: pseudo-destructors of two names */
template <class U> using id = U;
struct A { template <class U> using id = U; typedef int I; typedef float F; };
namespace M { typedef int I; typedef float F; struct B {}; }
typedef int I;
typedef int J;
void destroy(int *p, float *q, M::B *b)
{
    p->I::~J();
    p->id<int>::~id<int>();
    p->A::template id<int>::~id<int>();
    p->::id<int>::~I();
    p->M::I::~I();
    q->A::F::~F();
    b->M::B::~B();
    p->A::F::~I();
    p->M::I::~F();
    p->M::~I();
    b->M::~B();
}
template <class U> void generic(U *p) { p->I::~J(); }
template void generic(int *);

/* [class.mem]/22, /24: layout-compatible unions and derived classes */
union U1 { int a; double b; }; union U2 { double b; int a; };
union U3 { int a; float b; }; struct E {}; struct D1 : E { int a; };
struct D2 { int a; }; struct W { int a; [[no_unique_address]] E e; };
static_assert(__is_layout_compatible(U1, U2));
static_assert(!__is_layout_compatible(U1, U3));
static_assert(!__is_layout_compatible(U1, D2));
static_assert(__is_layout_compatible(D1, D2));
static_assert(!__is_layout_compatible(W, W const[1]));

/* alignas after a declarator-id, nullability before a constructor's name */
int aligned alignas(16) = 1;
static_assert(__alignof(aligned) == 16);
typedef int Wrong alignas(4);
struct Null { _Nonnull Null(); };
[[using clang: unknown]] int attributed;

/* a member function an instantiation names without a call */
struct Range { void begin(); static int s(); };
template <class R> concept Named = requires(R r) { r.begin; };
template <class R> concept Static = requires(R r) { r.s; };
static_assert(!Named<Range> && Static<Range>);

/* CWG2770: the constraint first, then the other parameters' types */
template <class V> struct One { static_assert(sizeof(V) == 1); using type = int; };
template <class V> int g(V v, typename One<V>::type) requires (sizeof(v) == 1);
template <class V> int g(V v, long);
int i = g(1, 2) + g('a', 2);

struct Postfix { int operator++(int) = default; };
