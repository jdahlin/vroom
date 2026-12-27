/* cxx-run-flags: -std=c++20 */
// [basic.lookup.argdep]/3: a call whose name unqualified lookup finds as a
// class member has no argument-dependent lookup: a better function of the
// argument's namespace is no candidate, and the argument's class is not
// completed (libstdc++'s is_nothrow_convertible of a pointer to a class with
// a member of a class still incomplete)
namespace lib
{
struct Value {};
int take(Value) { return 1; }
template <class T> int pass(T *) { return 1; }
} // namespace lib
struct Caller {
    template <class T> static int take(T) { return 0; }
    template <class T> static int pass(T) { return 0; }
    template <class T> static int call(T t) { return take(t) + pass(&t); }
    static int plain(lib::Value v) { return take(v) + pass(&v); }
};
template <class T> T &&declval() noexcept;
template <bool B> struct Bool {
    static constexpr bool value = B;
};
template <class F, class T> struct Convertible {
    template <class T1> static void aux(T1) noexcept;
    template <class F1, class T1>
    static Bool<noexcept(aux<T1>(declval<F1>()))> test(int);
    template <class, class> static Bool<false> test(...);
    static constexpr bool value = decltype(test<F, T>(0))::value;
};
class Font;
template <class V> struct Slot {
    static_assert(sizeof(V) != 0);
    V v;
};
static_assert(Convertible<Slot<Font> *, const Slot<Font> *>::value);
class Font
{
  public:
    int size = 0;
};
int main()
{
    Slot<Font> s;
    return Caller::call(lib::Value()) + Caller::plain(lib::Value()) + s.v.size;
}
