// [expr.mptr.oper]/4: a member of a derived class applied to a base of a static
// object whose dynamic type has it.
template<int n> struct T : T<n-1> {};
template<> struct T<0> { int n; };
template<> struct T<30> : T<29> { int m; };
T<30> t30;
constexpr int (T<15>::*deepm) = (int(T<10>::*))&T<30>::m;
static_assert(&(t30.*deepm) == &t30.m, "");
constexpr T<5> *p = &t30;
static_assert(&(p->*(int(T<2>::*))deepm) == &t30.m, "");
int main()
{
    return 0;
}
