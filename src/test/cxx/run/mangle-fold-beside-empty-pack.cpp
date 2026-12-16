/* [abi:expressions] a fold beside the expansion of an empty pack counts its own pack's elements */
/* cxx-run-flags: -std=c++17 */
template <class... T> int test() { return 0; }
struct V { static constexpr int v = 1; };
template <class... Ts> struct C {
    template <class... Us>
    auto f(Us...) -> decltype(test<Ts...>() + (Us::v + ...)) { return 1; }
    template <class... Us>
    auto g(Us...) -> decltype(test<Ts...>() + (... + Us::v)) { return 1; }
};
int main() { C<> c; return c.f(V(), V()) + c.g(V(), V()) != 2; }
