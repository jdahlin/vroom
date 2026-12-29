//% flags -std=c++20
// An explicit conversion function to bool is no candidate for a class's
// parameter, so its constraint is not asked, which would be ill-formed here
// (libc++'s join_view, whose sentinel is made from it).
template <class T> struct Bad {
    static_assert(sizeof(T) == 0);
    static constexpr bool value = true;
};
template <class T> concept bad = Bad<T>::value;
template <class D> struct Interface {
    template <class E = D> explicit operator bool() const requires bad<E>;
};
struct View : Interface<View> {
    int value = 3;
};
template <bool C> struct Sentinel {
    int value = 0;
    Sentinel() = default;
    explicit Sentinel(View &v) : value(v.value) {}
    Sentinel(Sentinel<!C>) requires C {}
};
int main()
{
    View v;
    Sentinel<true> s{v};
    Sentinel<false> t(v);
    return s.value + t.value - 6;
}
