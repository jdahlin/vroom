/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.const]/5.18, [basic.life]: std::construct_at of a subobject of an
   element of std::allocator's storage, whose lifetime has begun */
using size_t = decltype(sizeof(0));

void *operator new(size_t, void *p) noexcept;

namespace std {
template <class T> struct allocator {
    constexpr T *allocate(size_t n)
    {
        return static_cast<T *>(::operator new(n * sizeof(T)));
    }
    constexpr void deallocate(T *p, size_t)
    {
        ::operator delete(p);
    }
};
template <class T> constexpr T *construct_at(T *p)
{
    return ::new (static_cast<void *>(p)) T();
}
} // namespace std

struct Text {
    char buffer[8];
    char *data;
    constexpr Text() : data(buffer)
    {
        std::construct_at(data);
        std::construct_at(data + 1);
    }
};

constexpr int made()
{
    std::allocator<Text> storage;
    Text *p = storage.allocate(2);
    std::construct_at(p);
    std::construct_at(p + 1);
    int held = p[1].data == p[1].buffer;
    storage.deallocate(p, 2);
    return held;
}
static_assert(made() == 1);

int main()
{
    return made() - 1;
}
