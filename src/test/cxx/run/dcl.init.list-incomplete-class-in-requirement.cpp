/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.prim.req]/4, [basic.def]/5: f({}) for a parameter of an incomplete
// class is an invalid expression: the requirement is not satisfied
// (std::is_implicitly_default_constructible of a map's forward-declared value)
template <class T>
inline constexpr bool implicitly_default =
    requires(void (&f)(T)) { f({}); };
class Font;
struct Plain {
    int a;
};
template <class T> struct Holder {
    T *p = nullptr;
    static constexpr bool value = implicitly_default<T>;
};
static_assert(implicitly_default<Plain> && !implicitly_default<Font>);
static_assert(!Holder<Font>::value);
class Font
{
  public:
    int size = 3;
};
int main()
{
    Font f;
    Holder<Font> h{&f};
    return h.p->size - 3;
}
