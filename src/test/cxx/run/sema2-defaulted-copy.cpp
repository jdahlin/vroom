/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.def.default] copy and move constructors and a copy
   assignment operator defaulted in their class: not user-provided, so
   trivial as the implicit ones ([class.copy.ctor]/11,
   [class.copy.assign]/9) and copying the object's bytes */
struct A {
    A() = default;
    A(const A &) = default;
    A &operator=(const A &) = default;
    int x;
    long y;
};
struct M {
    M() = default;
    M(M &&) = default;
    M(const M &) = default;
    int z;
};
struct B : A {
    B() = default;
    B(const B &) = default;
};
static_assert(__is_trivially_destructible(A));
static_assert(!__is_aggregate(A));
int main()
{
    A a;
    a.x = 4;
    a.y = 6;
    A b = a;
    A c;
    c = b;
    M m;
    m.z = 5;
    M n = m;
    B d;
    d.x = 1;
    B e = d;
    return c.x + int(c.y) + n.z + e.x - 16;
}
