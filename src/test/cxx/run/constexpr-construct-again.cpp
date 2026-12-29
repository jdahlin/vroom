/* [basic.life], [class.union.general]/6, [dcl.type.cv]/4 in constant
   expressions: what is constructed, destroyed and constructed again (libc++'s
   std::expected, std::map and std::tuple) */
using size_t = decltype(sizeof 0);
void *operator new(size_t, void *p) noexcept { return p; }
namespace std
{
template <class T, class... A> constexpr T *construct_at(T *at, A &&...a)
{
    return ::new (static_cast<void *>(at)) T(static_cast<A &&>(a)...);
}
template <class T> constexpr void destroy_at(T *at)
{
    at->~T();
}
} // namespace std
template <class T> constexpr void exchange(T &a, T &b)
{
    T t = a;
    a = b;
    b = t;
}

/* a variant member after a larger one of a class with a destructor */
struct Tells {
    bool *ended;
    long value;
    constexpr Tells(bool &e, long v) : ended(&e), value(v) {}
    constexpr ~Tells() { *ended = true; }
};
union Either {
    constexpr Either() {}
    constexpr ~Either() {}
    Tells large;
    int small;
};
constexpr bool smaller_after_larger()
{
    bool ended = false;
    Either e;
    std::construct_at(&e.large, ended, 3);
    std::destroy_at(&e.large);
    std::construct_at(&e.small, 7);
    if (!ended || e.small != 7)
        return false;
    ended = false;
    std::construct_at(&e.large, ended, 4);
    long value = e.large.value;
    std::destroy_at(&e.large);
    return ended && value == 4;
}
static_assert(smaller_after_larger());

/* a class whose first member is const */
struct Pair {
    const int first;
    long second;
};
constexpr bool const_first_member()
{
    union Storage {
        constexpr Storage() : pair{1, 2} {}
        constexpr ~Storage() {}
        Pair pair;
    } s;
    std::destroy_at(&s.pair);
    std::construct_at(&s.pair, Pair{3, 4});
    int first = s.pair.first;
    std::destroy_at(&s.pair);
    return first == 3;
}
static_assert(const_first_member());

/* a mutable member of a const member */
struct Mutable {
    mutable int i;
};
struct Holds {
    const Mutable m;
};
constexpr bool mutable_of_const()
{
    Holds x{{1}}, y{{2}};
    exchange(x.m.i, y.m.i);
    return x.m.i == 2 && y.m.i == 1;
}
static_assert(mutable_of_const());

int main()
{
    return smaller_after_larger() && mutable_of_const() ? 0 : 1;
}
