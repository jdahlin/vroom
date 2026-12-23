/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [temp.arg.explicit]/3, [expr.unary.op]/4: &T::template f<N> names the specialization, also where the class overloads f with functions */
struct State {};
struct Phi {};
struct Store {};
struct Analyzer {
    int process(Phi *, const State &) { return 1; }
    template <class N> int process(N *, const State &) { return 2; }
};
template <class T, class N> constexpr bool has_specific()
{
    using Signature = int (T::*)(N *, const State &);
    return static_cast<Signature>(&T::process) != &T::template process<N>;
}
static_assert(has_specific<Analyzer, Phi>());
static_assert(!has_specific<Analyzer, Store>());
template <class T> int called(T t)
{
    auto p = &T::template process<Phi>;
    return (t.*p)(nullptr, State());
}
int main() { return called(Analyzer()) != 2; }
