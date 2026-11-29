/* cxx-run-flags: -std=c++20 */
// [over.match.class.deduct]/3: a placeholder for a deduced class type named
// by an alias template `template<class R> using guard = guard_impl<R>`: the
// guides are those of guard_impl (libc++'s __exception_guard, which locale.cpp
// writes `__exception_guard guard([&] { ... });`).  Declarations and a
// functional cast; the closure type is deduced as the class template argument.
template <class R>
struct guard_impl {
    explicit guard_impl(R r) : r_(r), done_(false) {}
    guard_impl(guard_impl &&o) : r_(o.r_), done_(o.done_) { o.done_ = true; }
    ~guard_impl()
    {
        if (!done_)
            r_();
    }
    void complete() { done_ = true; }
    R r_;
    bool done_;
};
template <class R>
using guard = guard_impl<R>;

template <class A, class B>
struct pair_impl {
    A a;
    B b;
};
template <class A, class B>
pair_impl(A, B) -> pair_impl<A, B>;
template <class A, class B>
using pair_of = pair_impl<A, B>;

int hits;

int main()
{
    int bad = 0;
    {
        guard g([&] { hits++; });
    }
    if (hits != 1)
        bad |= 1;
    {
        guard g([&] { hits += 10; });
        g.complete();
    }
    if (hits != 1)
        bad |= 2;
    {
        auto g = guard([&] { hits += 100; });
        (void)g;
    }
    if (hits != 101)
        bad |= 4;
    pair_of p(3, 4L);
    if (p.a != 3 || p.b != 4)
        bad |= 8;
    return bad;
}
