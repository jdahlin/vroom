/* [impl.clang] a conversion function template makes no surrogate call
   function ([over.call.object]/2): an object whose class has only such
   a conversion is not callable (gmock's DoDefaultAction in
   std::function's constraint) */
template <class T> T &&dv();
template <class F> struct action {
    int n = 7;
};
struct default_action {
    template <class F> operator action<F>() const { return action<F>(); }
};
int plain(int x) { return x + 1; }
struct to_pointer {
    template <class F> operator F *() const { return &plain; }
};
template <class F, class = decltype(dv<F &>()(1))>
constexpr bool callable(int) { return true; }
template <class F> constexpr bool callable(long) { return false; }
static_assert(!callable<default_action>(0), "");
static_assert(!callable<to_pointer>(0), "");
int main()
{
    action<int()> a = default_action();
    return a.n == 7 && to_pointer().operator decltype(&plain)()(1) == 2 ? 0 : 1;
}
