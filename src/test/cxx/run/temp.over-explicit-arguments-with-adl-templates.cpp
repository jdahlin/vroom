// [temp.over]/1 with [basic.lookup.argdep]/4: f<T>(x) where unqualified
// lookup finds one function template and argument-dependent lookup adds
// another of the name; the explicit template arguments go to both (gmock's
// VariantMatcher: holds_alternative<T>(value) beside its own
// holds_alternative<T>(), std's found by ADL; llvm's DataAccessProfTest)
namespace lib {
template <class... Ts> struct variant {
    int index;
};
template <class T, class... Ts>
constexpr bool holds_alternative(const variant<Ts...> &v)
{
    return v.index == 1;
}
template <class T, class... Ts> int get(const variant<Ts...> &v)
{
    return v.index * 10;
}
} // namespace lib

namespace matcher {
template <typename T> void holds_alternative() {}
template <typename T> void get() {}
bool plain(const lib::variant<int, long> &value)
{
    return holds_alternative<long>(value);
}
template <typename T, typename Variant> bool templ(const Variant &value)
{
    return holds_alternative<T>(value);
}
template <typename T> struct VariantMatcher {
    template <typename Variant> bool match(const Variant &value) const
    {
        return holds_alternative<T>(value) && get<T>(value) == 10;
    }
};
} // namespace matcher

int main()
{
    lib::variant<int, long> v{1};
    if (!matcher::plain(v) || !matcher::templ<long>(v))
        return 1;
    if (!matcher::VariantMatcher<long>().match(v))
        return 2;
    return 0;
}
