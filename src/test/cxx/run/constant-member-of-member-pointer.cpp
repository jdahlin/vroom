// [expr.mptr.oper]/4: a member of a static object's member stays apart from
// the same member of the object's base.
struct A {
    int x;
};
struct D : A {
    A a;
};
D d;
constexpr int A::*pm = &A::x;
static_assert(&(d.a.*pm) == &d.a.x, "");
static_assert(&(d.*pm) != &d.a.x, "");

int main()
{
    return 0;
}
