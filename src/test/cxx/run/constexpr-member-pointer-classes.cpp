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

// converted member pointers held by a constant object: data ([conv.mem]/2
// with the base's offset) and a member function's
struct Pad {
    int pad[3];
};
struct C : Pad, B {
    constexpr C() : B(5, 6) {}
};
struct Holder {
    constexpr Holder()
        : up(static_cast<int A::*>(&B::m)), down(&A::n),
          call(static_cast<int (A::*)() const>(&B::g))
    {
    }
    int A::*up;
    int C::*down;
    int (A::*call)() const;
};
constexpr Holder holder;
static_assert(b.*holder.up == 13, "");
static_assert((b.*holder.call)() == 23, "");

int main()
{
    B local(1, 2);
    if (read(local, to_base) != 2 || local.*to_derived != 1)
        return 1;
    static_assert(as_base.*to_base == 13, "");
    if (as_base.*to_base != 13)
        return 2;
    C c;
    const A &c_base = c;
    if (c_base.*holder.up != 6 || c.*holder.down != 5 ||
        (c_base.*holder.call)() != 12)
        return 3;
    return 0;
}
