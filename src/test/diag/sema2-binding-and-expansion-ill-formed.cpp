/* diag-vxx-flags: -std=c++20 -fsema2 -pedantic */
/* what a structured binding of nothing, a closure type or an explicitly
   copied array is, and an expansion a placeholder is deduced from */
#define private public
#undef private
#define inline inline
#define override
#define __const const
struct Nothing {
} nothing;
int one[1];
auto [] = nothing;
auto [] = one;
struct Explicit {
    Explicit() = default;
    explicit Explicit(const Explicit &) = default;
};
void f(int n)
{
    auto [x] = [n] {};
    Explicit from[1];
    auto [copied] = from;
    auto [direct](from);
    using Array = Explicit[1];
    auto [made] = Array{};
}
template <class T> auto after(T) requires true -> bool;
int still;
template <class... A> void deduced(A... a)
{
    [y(a...)] { return y; }();
}
template void deduced(int);
template void deduced();
template void deduced(int, int);
template <class... A> void variable(A... a)
{
    auto y{a...};
}
template void variable();
template <class... A> void unexpanded(A... a)
{
    auto l = [a] {};
}
template <class... A> struct Bases : A... {
    using A::operator()...;
    void g(int n) { (*this)(n); }
};
void g()
{
    Bases<> none;
    none.g(1);
}
struct Takes;
struct Loops {
    Loops(const Takes &);
    Loops(Loops &);
};
struct Takes {
    Takes(Loops);
};
Loops loops(const Loops &l)
{
    return l;
}
