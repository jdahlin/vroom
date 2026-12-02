// [dcl.fct.default], [temp.inst]/12: a default argument is analysed where it is
// declared, unevaluated; a call that uses it needs the function template
// specializations it names, whose definitions are instantiated then.  vcc
// wanted only constructors', and V8's
//   Maybe<ShouldThrow> should_throw = Nothing<ShouldThrow>()
// on Object::SetProperty and friends called a weak undefined Nothing<..>,
// address 0: d8 crashed in StoreLookupSlot (eval, with, proxies).
template <class T> struct maybe {
    constexpr maybe() = default;
    bool has_value = false;
    T value{};
};
template <class T> inline constexpr maybe<T> nothing() { return {}; }
template <class T> inline maybe<T> just(T v)
{
    maybe<T> m;
    m.has_value = true;
    m.value = v;
    return m;
}
enum class should_throw { throw_error, dont_throw };
struct object {
    static int set(int x, maybe<should_throw> s = nothing<should_throw>());
    template <class T> static T get(T fallback, maybe<T> m = nothing<T>())
    {
        return m.has_value ? m.value : fallback;
    }
};
int object::set(int x, maybe<should_throw> s) { return x + (s.has_value ? 10 : 1); }
int main()
{
    if (object::set(1) != 2 || object::set(1, just(should_throw::dont_throw)) != 11)
        return 1;
    return object::get(3) != 3 || object::get<long>(4) != 4;
}
