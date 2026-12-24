/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */

/* [dcl.spec.auto]/13: a specialization uses the placeholder too */
template <class T> auto deduced() { return 0; }
extern template int deduced<char>();
extern template auto deduced<long>();

/* /11: the type of every function of the set is asked for */
namespace sets
{
auto f();
auto f(int);
int &g(int (*)());
char &g(int (*)(int));
auto f() { return 0; }
int &b = g(f);
auto f(int) { return 0.0; }
} // namespace sets

/* /14 */
struct S {
    virtual auto f() { return 0; }
    virtual int g();
};
struct T : S {
    int f();
    auto g();
};

struct A : decltype(auto) {
};
struct B {
    B() : decltype(auto)() {}
};

/* [class.conv.fct]/1: declared all the same */
struct X {
    operator auto() -> int { return 0; }
} x;
int k = x.operator auto();
struct Y {
    operator auto() -> int & { return 0; }
};

/* [basic.scope.hiding]/1: an ill-formed declaration hides the outer one */
template <class = int> struct a;
auto c() { return 1; }
int h()
{
    auto c = undeclared;
    return c;
}
auto i()
{
    a c;
    return c;
}

/* [temp.inst]/7: the constraint's variable is ill-formed where it is asked */
template <class V> constexpr bool of_value = V::value;
template <class V> concept Never = false && of_value<int>;
static_assert(!Never<int>);
template <class V> requires of_value<V *> struct Asked {};
Asked<int> asked;
