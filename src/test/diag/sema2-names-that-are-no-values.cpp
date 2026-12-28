/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
/* names that are no expressions, the traits of types that ask for one kind
   of type, structured binding packs, and what a lambda's captures hide */
namespace names
{
class A;
enum E { e };
typedef int I;
namespace N
{
}
template <class T> struct C;
template <class T> constexpr int v = 1;
template <class T> using L = T;
template <class T> concept K = true;
int a = A;
int b = (E);
int c = I;
int d = N;
int f = C;
int g = v;
int h = L;
int i = K;
template <class T, template <class> class TT> int in_template()
{
    return T + TT;
}
} // namespace names

namespace builtins
{
struct S {
    int x, y;
};
union U {
    int x;
};
class P {
    int hidden;
};
int lanes = __builtin_vectorelements(int);
int scalar = __builtin_structured_binding_size(int);
int one_of = __builtin_structured_binding_size(U);
int private_ = __builtin_structured_binding_size(P);
static_assert(__builtin_structured_binding_size(S) == 2);
} // namespace builtins

namespace packs
{
struct S {
    int a, b, c;
};
void outside(S s)
{
    auto [x, ...rest] = s;
}
template <class T> int two(T t)
{
    auto [... x, ... y] = t;
    return 0;
}
template <class T> int unexpanded(T t)
{
    auto [... x] = t;
    return x;
}
template <class T> void too_many()
{
    auto [a, b, c, d, ... e] = S();
}
} // namespace packs

namespace lambdas
{
void f(int p)
{
    int a = 1;
    int p = 2;
    auto l = [b = a] { int b = 0; };
    auto m = [a, p]<typename p, int a>() {};
}
} // namespace lambdas

namespace constraints
{
struct B {
    static int add(int a, int b)
    {
        return a + b;
    }
};
template <typename T> concept Adds = T::add(1, 2) == 3;
template <Adds T> void f(T);
void g()
{
    f(B{});
}
class Hidden {
    static constexpr bool value = true;
};
template <typename T> concept Reads = T{}.value;
static_assert(Reads<Hidden>);
} // namespace constraints
