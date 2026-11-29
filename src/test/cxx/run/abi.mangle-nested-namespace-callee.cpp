/* [abi:expressions]: A::B::f as a callee in a dependent decltype,
   sr 1A 1B E 1f */
namespace absl { namespace ci {
template <class T> T &&declval() noexcept;
template <class F, class... A> int DecomposePair(F &&f, A &&...a) { return f(a...); }
struct Base {
    template <class F, class... Args>
    static decltype(absl::ci::DecomposePair(declval<F>(), declval<Args>()...))
    apply(F &&f, Args &&...args) { return absl::ci::DecomposePair(static_cast<F &&>(f), static_cast<Args &&>(args)...); }
};
}}
int twice(int x) { return 2 * x; }
int main() { return absl::ci::Base::apply(twice, 4) != 8; }
