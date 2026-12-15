// [dcl.align]/1, [dcl.attr.nodiscard]: an attribute-specifier-seq after the
// class-key of an attribute without effect and an alignment-specifier,
// [[nodiscard]] alignas(...), of a class and a class template whose
// alignment depends on its parameter (llvm's ADT/Repeated.h)
typedef unsigned long long size_t;
namespace std {
template <class T> constexpr const T &max(const T &a, const T &b)
{
    if (a < b)
        return b;
    return a;
}
} // namespace std
struct [[nodiscard]] alignas(16) Plain {
    int a;
};
template <typename T>
struct [[nodiscard]] alignas(std::max(size_t{16}, alignof(T))) Repeated {
    T storage;
    size_t count;
    Repeated(size_t n, T value) : storage(value), count(n) {}
};
struct alignas(32) Wide {
    int v;
};
static_assert(alignof(Plain) == 16);
static_assert(alignof(Repeated<char>) == 16);
static_assert(alignof(Repeated<Wide>) == 32);
int main()
{
    Plain p{3};
    Repeated<char> r(4, 'x');
    Repeated<Wide> w(2, Wide{5});
    if (reinterpret_cast<unsigned long long>(&w) % 32 != 0)
        return 1;
    return p.a + static_cast<int>(r.count) + w.storage.v - 12;
}
