/* cxx-run-flags: -std=c++20 -fsema2 */
// [except.spec]/13: the exception specification of a class template's
// assignment operator is instantiated when it is needed, also where the
// specialization was made with an argument that was incomplete then
// (ANGLE's PoolAllocator, std::vector<Segment>)
template <class T> struct Traits {
    static constexpr bool quiet() { return true; }
    static constexpr bool small() { return sizeof(T) < 8; }
};
template <class T> struct Vec {
    Vec() {}
    Vec(Vec &&o) noexcept(Traits<T>::quiet()) : p(o.p) {}
    Vec &operator=(Vec &&o) noexcept(Traits<T>::quiet())
    {
        p = o.p;
        return *this;
    }
    Vec &operator=(int) noexcept(Traits<T>::small()) { return *this; }
    void swap(Vec &) noexcept(Traits<T>::small()) {}
    T *p = nullptr;
};
struct Pool {
    struct Segment;
    struct Large;
    Vec<Segment> v;
    Vec<Large> w;
};
struct Holder {
    Vec<Pool::Segment> v;
};
struct Pool::Segment {
    int n;
};
struct Pool::Large {
    int n[4];
};
static_assert(__is_nothrow_assignable(Vec<Pool::Segment> &, Vec<Pool::Segment>));
static_assert(__is_nothrow_assignable(Pool &, Pool));
static_assert(__is_nothrow_constructible(Holder, Holder));
static_assert(__is_nothrow_assignable(Holder &, Holder));
int main()
{
    Pool a, b;
    Pool::Segment s{4};
    a.v.p = &s;
    b = static_cast<Pool &&>(a);
    if (!noexcept(b.v = 1) || noexcept(b.w = 1) || !noexcept(b.v.swap(a.v)) ||
        noexcept(b.w.swap(a.w)))
        return 1;
    return b.v.p->n - 4;
}
