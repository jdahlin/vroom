/* [expr.const]/5.18, [allocator.members]: a constexpr vector of ints by
   std::allocator-style allocate/construct_at/destroy_at/deallocate, every
   allocation freed within the evaluation (C++20); in std:: as clang
   allows the casts and placement new there only */
typedef decltype(sizeof(0)) size_t;
inline void *operator new(size_t, void *p) noexcept { return p; }
namespace std {
template <class T> struct allocator {
    constexpr T *allocate(size_t n)
    {
        return static_cast<T *>(::operator new(n * sizeof(T)));
    }
    constexpr void deallocate(T *p, size_t) { ::operator delete(p); }
};
template <class T, class... A> constexpr T *construct_at(T *p, A... a)
{
    return ::new (static_cast<void *>(p)) T(a...);
}
template <class T> constexpr void destroy_at(T *p) { p->~T(); }
}
using namespace std;

struct counter {
    int *live;
    int v;
    constexpr counter(int *l, int x) : live(l), v(x) { ++*live; }
    constexpr ~counter() { --*live; }
};

constexpr int sum()
{
    allocator<int> a;
    int *p = a.allocate(4);
    for (int i = 0; i < 4; i++)
        construct_at(p + i, i * 3);
    int s = 0;
    for (int i = 0; i < 4; i++)
        s += p[i];
    for (int i = 0; i < 4; i++)
        destroy_at(p + i);
    a.deallocate(p, 4);
    return s;
}
static_assert(sum() == 18);

constexpr int objects()
{
    int live = 0;
    allocator<counter> a;
    counter *p = a.allocate(3);
    for (int i = 0; i < 3; i++)
        construct_at(p + i, &live, i);
    int s = live * 10 + p[2].v;
    for (int i = 0; i < 3; i++)
        destroy_at(p + i);
    a.deallocate(p, 3);
    return s + live;
}
static_assert(objects() == 32);

int main() { return 0; }
