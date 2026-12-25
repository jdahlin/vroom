/* diag-vxx-flags: -std=c++20 -fsema2 */
/* after a syntax error, what parsed is checked: [expr.const] here */
int broken(int n)
{
    1u: return n;
}

constexpr int divide(int a) { return a / 0; }
static_assert(divide(1) == 0);

/* a consteval default constructor under an implicit one */
struct A {
    int v;
    consteval A() : v(1) {}
};
struct B {
    A a;
};
constexpr B b;
static_assert(b.a.v == 2);

/* no result of array type, and no crash on the way to saying so */
template <typename T> T f(T *);
int n[10];
int &r = f(&n);

typedef const int *const (*S)[];
typedef const int *(*U)[];
void assign(S s, U u)
{
    u = s;
}

/* no crash naming the global scope from a namespace */
void global(int);
namespace N {
void ::global(int) {}
}
