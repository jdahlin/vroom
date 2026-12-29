/* An overload set of closures, as std::visit's and V8's string dispatch: its constructor takes the closures by value,
 * and is inlined whether a register's piece of one is a pointer (the reference it was made with) or an i64.
 *
 * Why: the two types were taken for two signatures, and every one of V8's string compares wrote 40 slots and called.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20
 * COUNT: _Z4sizeiPKvPKhl: call: 1
 */
template <class T> constexpr T &&moved(T &t) { return static_cast<T &&>(t); }
template <class... T> struct Overload final : T... {
    explicit constexpr Overload(T... t) : T(moved(t))... {}
    using T::operator()...;
};
template <class... T> Overload(T...) -> Overload<T...>;
struct A { int v; };
struct B { long v; };
template <class F> inline int visit(int k, const void *p, F &&f)
{
    if (k)
        return f(*static_cast<const A *>(p));
    return f(*static_cast<const B *>(p));
}
struct Vec { const unsigned char *p; long n; };
bool same(const unsigned char *, long, long);
template <int K> inline __attribute__((always_inline)) int equal(int k, const void *p, Vec v, const bool &guard)
{
    const unsigned char *data = v.p; long len = v.n; int slice = K;
    return visit(k, p, Overload{[&](const A &a) { return int(same(data + slice, a.v, len)) + guard; }, [&](const B &b) { slice += b.v; return int(b.v - len); }});
}
template <int K> int entry(int k, const void *p, Vec v) { const bool on = k > 3; return equal<K>(k, p, v, on); }
int size(int k, const void *p, const unsigned char *d, long n) { return entry<2>(k, p, Vec{d, n}); }
