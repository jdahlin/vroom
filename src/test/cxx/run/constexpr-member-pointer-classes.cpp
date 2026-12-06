// [expr.mptr.oper]/2-4 in constant evaluation: a pointer to a member of a
// base or derived class applied to an object, and the converted member
// pointers ([conv.mem]/2, [expr.static.cast]/12) as constants.
struct A {
    constexpr A(int n) : n(n) {}
    int n;
    constexpr int f() const { return n + 3; }
};
struct B : A {
    constexpr B(int n, int m) : A(n), m(m) {}
    int m;
    constexpr int g() const { return n + m + 1; }
};
constexpr B b(9, 13);
static_assert(B(4, 11).*&A::n == 4, "");
static_assert(B(4, 11).*(int(A::*))&B::m == 11, "");
static_assert((&b)->*&A::n == 9, "");
static_assert((&b)->*(int(A::*))&B::m == 13, "");
static_assert((B(4, 11).*&A::f)() == 7, "");
static_assert((B(4, 11).*(int(A::*)() const)&B::g)() == 16, "");
static_assert(((&b)->*&A::f)() == 12, "");

constexpr int A::*to_base = static_cast<int A::*>(&B::m);
int B::*to_derived = &A::n;
constexpr const A &as_base = b;

int read(const A &a, int A::*p) { return a.*p; }

int main()
{
    B local(1, 2);
    if (read(local, to_base) != 2 || local.*to_derived != 1)
        return 1;
    static_assert(as_base.*to_base == 13, "");
    if (as_base.*to_base != 13)
        return 2;
    return 0;
}
