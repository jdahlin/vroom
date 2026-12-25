/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.argdep]/4.3: one hidden friend befriended by both argument
// classes is one candidate
namespace N {
struct B;
struct C;
struct A { int v; friend constexpr C operator/(const A &a, const B &b) noexcept; };
struct B { int v; friend constexpr C operator/(const A &a, const B &b) noexcept; };
struct C {
    int x;
    friend constexpr C operator/(const N::A &a, const N::B &b) noexcept
    {
        return {a.v * 10 + b.v};
    }
    friend constexpr C operator/(int a, const N::B &b) noexcept { return N::A{a} / b; }
};
}
int main()
{
    N::A a{1};
    N::B b{2};
    return (a / b).x == 12 ? 0 : 1;
}
