// [expr.static.cast]/11: a pointer to a base of a variable that is no
// constant cast back down: the variable's class is the dynamic type
template <int n> struct T : T<n - 1> {};
template <> struct T<0> { int n; };
T<17> t17;
constexpr T<5> *p17_5 = &t17;
constexpr T<13> *p17_13 = (T<13> *)p17_5;
constexpr T<17> *p17_17 = (T<17> *)p17_13;
static_assert(p17_17 == &t17, "");
static_assert(&p17_13->n == &t17.n, "");

int main()
{
    p17_13->n = 4;
    return t17.n == 4 && p17_17 == &t17 ? 0 : 1;
}
