// -fvir-cxx=only: calls of noinline, noreturn and library functions, and
// std::move/addressof, which are their argument ([ext:gnu_library_builtins])
/* cxx-run-vflags: -fvir-cxx=only */
namespace std
{
template <class T> T &&move(T &x) noexcept;
template <class T> T *addressof(T &x) noexcept;
} // namespace std
extern "C" [[noreturn]] void abort();
[[gnu::noinline]] int take(int &&x)
{
    return x + 1;
}
int main()
{
    int v = 41;
    char to[3];
    __builtin_memcpy(to, "ab", 3);
    if (take(std::move(v)) != 42 || std::addressof(v) != &v || to[1] != 'b')
        abort();
    return 0;
}
