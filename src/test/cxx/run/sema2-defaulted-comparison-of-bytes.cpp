/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.compare.default]/3: a subobject's comparison that the definition
   of the defaulted one is the first to instantiate is usable: what its
   probes fail at is theirs */
namespace probe
{
template <class T> constexpr bool is_small = sizeof(T) == 1;
template <class T>
concept Sized = requires { typename T::size_type; };
struct Plain {};
template <class P> struct Traits {};
template <class P>
auto unwrap(const P &p) -> decltype(Traits<P>::to(p))
{
    return Traits<P>::to(p);
}
template <class P, class... None> P unwrap(const P &p, None...)
{
    return p;
}
template <class T, class = typename T::size_type> int size(int)
{
    return 1;
}
template <class T> int size(long)
{
    return 0;
}
template <class T> auto deduced(const T &x, const T &y)
{
    static_assert(!Sized<Plain>);
    return unwrap(x.value) - unwrap(y.value) + size<Plain>(0);
}
} // namespace probe

template <class T> struct Box {
    T value;
    friend constexpr auto operator==(const Box &x, const Box &y)
    {
        return probe::deduced(x, y) == 0;
    }
};

template <class K> struct Holder {
    Box<K> data;
    bool operator==(const Holder &) const = default;
};

int main()
{
    Holder<unsigned char> a{{1}}, b{{1}};
    return !(a == b);
}
