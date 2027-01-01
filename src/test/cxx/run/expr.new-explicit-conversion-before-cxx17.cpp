// cxx-run-flags: -std=c++14
// [expr.new], [over.match.copy]/1.2: a new-initializer direct-initializes, so
// before C++17 too an explicit conversion function converts to the class made
// (Boost.Geometry: std::vector::emplace_back's noexcept-specifier).

using size_t = decltype(sizeof 0);
void *operator new(size_t, void *at) noexcept
{
    return at;
}
template <class T> T &&declval() noexcept;

struct Made {
    int value;
    Made(int a, int b) : value(a + b) {}
};
struct Source {
    explicit operator Made() const noexcept { return Made(2, 3); }
};
struct Throwing {
    explicit operator Made() const { return Made(4, 5); }
};

template <class T, class... A> struct Constructs {
    static constexpr bool nothrow =
        noexcept(::new (declval<void *>()) T(declval<A>()...));
};
static_assert(Constructs<Made, Source &>::nothrow, "");
static_assert(!Constructs<Made, Throwing &>::nothrow, "");

template <class T, class A> int made(A &&from)
{
    alignas(T) char room[sizeof(T)];
    return (::new (room) T(static_cast<A &&>(from)))->value;
}

int main()
{
    Source source;
    if (made<Made>(source) != 5 || made<Made>(Throwing()) != 9)
        return 1;
    alignas(Made) char room[sizeof(Made)];
    return (new (room) const Made(source))->value == 5 ? 0 : 2;
}
