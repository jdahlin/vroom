// [expr.const]/5.18, [allocator.members]: storage allocated in a constant
// evaluation and not deallocated by its end is not a constant expression
typedef decltype(sizeof(0)) size_t;
namespace std {
template <class T> struct allocator {
    constexpr T *allocate(size_t n)
    {
        return static_cast<T *>(::operator new(n * sizeof(T)));
    }
    constexpr void deallocate(T *p, size_t) { ::operator delete(p); }
};
} // namespace std
constexpr int freed()
{
    std::allocator<int> a;
    int *p = a.allocate(2);
    a.deallocate(p, 2);
    return 1;
}
constexpr int leaked()
{
    std::allocator<int> a;
    int *p = a.allocate(2);
    (void)p;
    return 1;
}
static_assert(freed() == 1, "");
static_assert(leaked() == 1, ""); /*% error */
