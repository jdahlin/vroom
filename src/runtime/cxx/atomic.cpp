// What the compiler calls for an atomic object of a size that no instruction has: a lock that its address chooses.
// The names are libatomic's.  A program that has libatomic's too has these, or it, for all of them: one lock each.
#include <mutex>

namespace std
{
inline namespace __v1
{

static constinit mutex locks[64];
static mutex &lock_of(const volatile void *p)
{
    const size_t address = reinterpret_cast<size_t>(p);
    return locks[(address >> 4 ^ address >> 12) % 64];
}

extern "C" {
void load_any(size_t n, const volatile void *p, void *to, int) noexcept
    __asm__("__atomic_load");
void store_any(size_t n, volatile void *p, const void *from, int) noexcept
    __asm__("__atomic_store");
void exchange_any(size_t n, volatile void *p, const void *from, void *to,
                  int) noexcept __asm__("__atomic_exchange");
bool compare_exchange_any(size_t n, volatile void *p, void *old,
                          const void *from, int, int) noexcept
    __asm__("__atomic_compare_exchange");
bool is_lock_free(size_t n, const volatile void *p) noexcept
    __asm__("__atomic_is_lock_free");

bool is_lock_free(size_t n, const volatile void *p) noexcept
{
    return n <= 8 && !(n & (n - 1)) &&
           (!p || reinterpret_cast<size_t>(p) % n == 0);
}
void load_any(size_t n, const volatile void *p, void *to, int) noexcept
{
    const lock_guard<mutex> guard(lock_of(p));
    __builtin_memcpy(to, const_cast<const void *>(p), n);
}
void store_any(size_t n, volatile void *p, const void *from, int) noexcept
{
    const lock_guard<mutex> guard(lock_of(p));
    __builtin_memcpy(const_cast<void *>(p), from, n);
}
void exchange_any(size_t n, volatile void *p, const void *from, void *to,
                  int) noexcept
{
    const lock_guard<mutex> guard(lock_of(p));
    char *const a = static_cast<char *>(const_cast<void *>(p));
    for (size_t i = 0; i < n; ++i) { // (from and to may be one object)
        const char c = a[i];
        a[i] = static_cast<const char *>(from)[i];
        static_cast<char *>(to)[i] = c;
    }
}
bool compare_exchange_any(size_t n, volatile void *p, void *old,
                          const void *from, int, int) noexcept
{
    const lock_guard<mutex> guard(lock_of(p));
    void *const a = const_cast<void *>(p);
    if (__builtin_memcmp(a, old, n)) {
        __builtin_memcpy(old, a, n);
        return false;
    }
    __builtin_memcpy(a, from, n);
    return true;
}
}

} // namespace __v1
} // namespace std
