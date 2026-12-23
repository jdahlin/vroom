/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.new]/19: no allocation function taking the alignment matches a
// placement new of an over-aligned type, so the alignment argument is
// removed, also when one candidate alone takes that many arguments
typedef decltype(sizeof 0) size_t;
namespace std
{
enum class align_val_t : size_t {};
struct nothrow_t {
};
} // namespace std
void *operator new(size_t, std::align_val_t, const std::nothrow_t &) noexcept;
void *operator new(size_t, const std::nothrow_t &) noexcept;
void *operator new(size_t, void *at) noexcept
{
    return at;
}
struct alignas(64) S {
    int x;
};
alignas(64) unsigned char buffer[sizeof(S)];
int main()
{
    buffer[0] = 7;
    S *s = ::new (static_cast<void *>(buffer)) S();
    return s == static_cast<void *>(buffer) && s->x == 0 ? 0 : 1;
}
