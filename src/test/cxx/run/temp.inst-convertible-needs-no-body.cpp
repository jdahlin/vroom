/* cxx-run-flags: -std=c++20 */
// [temp.inst]/8: whether a conversion is well-formed does not instantiate the
// definition of the converting constructor it would call, which is ill-formed
// for these arguments (Skia's SkSpan in std::optional).
template <class C> constexpr auto data(C &c) -> decltype(c.data())
{
    return c.data();
}
template <class T> struct Span {
    constexpr Span(T *q) : p(q) {}
    template <class C> constexpr Span(C &&c) : Span(data(c)) {}
    T *p;
};
struct None {};
struct Some {
    constexpr const char *data() { return "s"; }
};
static_assert(__is_convertible(None, Span<const char>));
static_assert(__is_convertible(const int &, Span<const char>));
static_assert(!__is_nothrow_convertible(None, Span<const char>));
static_assert(__is_constructible(Span<const char>, None));
void take(Span<const char>);
static_assert(sizeof(take(None{}), 1) == sizeof(int));
static_assert(!noexcept(take(None{})));
int main()
{
    Some some;
    Span<const char> s = some;
    return *s.p != 's';
}
