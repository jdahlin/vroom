/* cxx-run-flags: -std=c++20 -fsema2 */
// [except.spec]/13: a noexcept-specifier of a member function of a class
// template is instantiated only when needed: one that asks for an argument
// class still incomplete (std::tuple<Slot *>'s swap) waits until a noexcept
// operator, or the function's definition, needs it
template <class T> T &&declval() noexcept;
template <class T> void swap(T &a, T &b) noexcept
{
    T t = a;
    a = b;
    b = t;
}
template <class V> struct Slot {
    V v; // complete V needed with Slot
};
template <class... T> struct Tuple;
template <class T> struct Tuple<T> {
    T t;
    void exchange(Tuple &o) noexcept(noexcept(swap(declval<T &>(), o.t)))
    {
        swap(t, o.t);
    }
    void loud(Tuple &o) noexcept(sizeof(*t) == 1) { swap(t, o.t); }
    int size() noexcept(sizeof(*t) == 4) { return sizeof(*t); }
};
class Font;
struct Strike {
    Tuple<Slot<Font> *> slots;
    Tuple<Font *> fonts;
};
class Font
{
  public:
    int size = 3;
};
static_assert(noexcept(declval<Strike &>().slots.exchange(
    declval<Tuple<Slot<Font> *> &>())));
static_assert(!noexcept(declval<Strike &>().fonts.loud(
    declval<Tuple<Font *> &>())));
static_assert(noexcept(declval<Strike &>().fonts.size()));
int main()
{
    Slot<Font> a, b;
    b.v.size = 5;
    Strike s{{&a}, {&a.v}}, u{{&b}, {&b.v}};
    s.slots.exchange(u.slots);
    s.fonts.loud(u.fonts);
    return s.slots.t->v.size - 5 + s.fonts.t->size - u.fonts.size() - 1;
}
