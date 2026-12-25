/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.def.odr]/11: a variable template's specialization named only by the
// noexcept-specifier of a function called in a requires-expression has no
// definition; its argument, the closure type of a lambda there, has no name
template <class F> inline constexpr bool nothrow = sizeof(F) == 1;
template <class F> void call(F f) noexcept(nothrow<F>) {}
struct Value {
    template <class F> auto switch_on(F f) const 
    {
        call(f);
        return 2;
    }
};
template <class T>
concept HasSwitchOn = requires(T t) {
    t.switch_on([](const auto &) {});
};
int main()
{
    if (!HasSwitchOn<Value> || HasSwitchOn<int>)
        return 1;
    auto two = [](auto x) { (void)x; };
    const bool *used = &nothrow<decltype(two)>;
    return Value{}.switch_on(two) != 2 || !*used;
}
