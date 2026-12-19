/* cxx-run-flags: -std=c++20 */
// [temp.deduct.guide]/1: the simple-template-id of a deduction guide may name
// the guide's parameters, decltype(f(aw)): boost cobalt's as_tuple_t guides.
template <class T> T &&fwd(T &x) { return static_cast<T &&>(x); }
struct A {
    int operator co_await() { return 7; }
};
template <class T> struct wrap {
    wrap(A &) {}
    int ok() const { return sizeof(T) == sizeof(int) ? 7 : 0; }
};
template <class T>
    requires requires(T &&aw) { fwd<T>(aw).operator co_await(); }
wrap(T &&aw) -> wrap<decltype(fwd<T>(aw).operator co_await())>;

template <class Aw>
int f(Aw &&aw)
{
    struct lazy {
        Aw aw;
        int g() { return wrap(fwd<Aw>(aw)).ok(); }
    };
    return lazy{fwd<Aw>(aw)}.g();
}

int main()
{
    A a;
    return f(a) == 7 ? 0 : 1;
}
