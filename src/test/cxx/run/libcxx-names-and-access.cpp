//% flags -std=c++26
/* What libc++'s own tests found and no other test of ours held, each checked with clang. */
/* [expr.const] a nonnull function's address and an object's in a comparison with null */
[[gnu::returns_nonnull]] constexpr const int *given(const int *p) { return p; }
constexpr int object = 3;
static_assert(given(&object) != nullptr);
static_assert(__builtin_constant_p(&object == nullptr));
/* [class.friend]/9: a lambda-expression in a friend function has the friend's access */
class Closed {
    int hidden = 7;
    static int shared() { return 5; }
    friend int opened(const Closed &c)
    {
        return [&] { return c.hidden + [] { return shared(); }(); }();
    }
    friend int by_name(const Closed &);
};
int by_name(const Closed &c)
{
    auto read = [](const auto &x) { return x.hidden; };
    return read(c);
}
/* [expr.prim.lambda.capture] *this, and a deduced copy of it */
struct Counter {
    int n = 1;
    auto copy()
    {
        auto f = [*this]() mutable { return ++n; };
        f();
        return f() + n;
    }
    auto itself() const { return [self = *this] { return self.n; }(); }
};
/* [temp.res.general]/4: a type where `typename` may be left out */
template <class T> struct Uses {
    using type = T::type;
    T::type member{};
    auto get() const -> T::type { return member; }
    static constexpr auto size = sizeof(typename T::type);
};
struct Has {
    using type = long;
};
int main()
{
    Closed c;
    if (opened(c) != 12 || by_name(c) != 7)
        return 1;
    Counter counter;
    if (counter.copy() != 4 || counter.itself() != 1)
        return 2;
    Uses<Has> u;
    if (u.get() != 0 || Uses<Has>::size != sizeof(long))
        return 3;
    return 0;
}
