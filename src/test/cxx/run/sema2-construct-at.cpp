/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.const]/6: std::construct_at and the placement new in it, in constant
   evaluation and at run time */
namespace std
{
using size_t = decltype(sizeof(0));
}
inline void *operator new(std::size_t, void *p) noexcept
{
    return p;
}
namespace std
{
template <class T, class... Args>
constexpr T *construct_at(T *p, Args &&...args)
{
    return ::new (static_cast<void *>(p)) T(static_cast<Args &&>(args)...);
}
template <class T> constexpr void destroy_at(T *p)
{
    p->~T();
}
template <class T> struct allocator {
    constexpr T *allocate(size_t n)
    {
        return static_cast<T *>(::operator new(sizeof(T) * n));
    }
    constexpr void deallocate(T *p, size_t)
    {
        ::operator delete(p);
    }
};
} // namespace std

struct Counter {
    int value;
    int *ended;
    constexpr Counter(int value, int *ended) : value(value), ended(ended)
    {
    }
    constexpr ~Counter()
    {
        ++*ended;
    }
};

constexpr int on_the_heap()
{
    int ended = 0;
    std::allocator<Counter> a;
    Counter *p = a.allocate(3);
    int sum = 0;
    for (int i = 0; i < 3; i++)
        std::construct_at(p + i, i + 1, &ended);
    for (int i = 0; i < 3; i++) {
        sum += p[i].value;
        std::destroy_at(p + i);
    }
    a.deallocate(p, 3);
    return sum * 10 + ended;
}
static_assert(on_the_heap() == 63);

union Either {
    int number;
    char letter;
};
constexpr int other_member()
{
    Either e{.number = 1};
    std::construct_at(&e.letter, 'x');
    return e.letter;
}
static_assert(other_member() == 'x');

int main()
{
    if (on_the_heap() != 63)
        return 1;
    if (other_member() != 'x')
        return 2;
    return 0;
}
