// [impl.clang] std::move, std::forward, std::as_const and std::addressof
// of an inline namespace of std (libc++'s std::__1) are builtins too: no
// code, no symbol
namespace std
{
inline namespace v1
{
template <class T> constexpr T &&move(T &t) noexcept
{
    return static_cast<T &&>(t);
}
template <class T> constexpr T &&forward(T &t) noexcept
{
    return static_cast<T &&>(t);
}
template <class T> constexpr const T &as_const(T &t) noexcept
{
    return t;
}
template <class T> constexpr T *addressof(T &t) noexcept
{
    return __builtin_addressof(t);
}
} // namespace v1
} // namespace std

int f(int x)
{
    int &&r = std::move(x);
    const int &c = std::as_const(x);
    return *std::addressof(x) + std::forward<int>(x) + r + c;
}

int main()
{
    return f(1) - 4;
}
