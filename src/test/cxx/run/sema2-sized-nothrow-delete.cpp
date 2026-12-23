/* [replacement.functions]/2: <new> declares no deallocation function with
   both a size and a std::nothrow_t: a program's is an ordinary placement
   one, inline if it likes */
/* cxx-run-flags: -std=c++20 -fsema2 */
namespace std
{
using size_t = decltype(sizeof 0);
enum class align_val_t : size_t {};
struct nothrow_t {};
} // namespace std
static int calls;
inline void operator delete(void *, std::size_t,
                            const std::nothrow_t &) noexcept
{
    calls++;
}
inline void operator delete[](void *, std::size_t, std::align_val_t,
                              const std::nothrow_t &) noexcept
{
    calls++;
}

int main()
{
    operator delete(nullptr, 1ul, std::nothrow_t());
    operator delete[](nullptr, 1ul, std::align_val_t(8), std::nothrow_t());
    return calls - 2;
}
