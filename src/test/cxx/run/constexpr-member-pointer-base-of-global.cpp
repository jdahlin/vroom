// [expr.mptr.oper]/4: a pointer to a base's member applied to a variable
// that is no constant designates that member of the variable
template <int n> struct T : T<n - 1> {};
template <> struct T<0> { int n; };
struct A { int n; };
struct B : A {};
struct C : B {};
C c;
T<17> t17;
static_assert(&(c.*&A::n) == &c.n, "");
constexpr int(T<10>::*deepn) = &T<0>::n;
static_assert(&(t17.*deepn) == &t17.n, "");

int main()
{
    c.*&A::n = 3;
    t17.*deepn = 4;
    return c.n == 3 && t17.n == 4 ? 0 : 1;
}
