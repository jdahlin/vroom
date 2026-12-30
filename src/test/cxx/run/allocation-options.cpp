/* [expr.delete]/10 with -fsized-deallocation and -faligned-allocation in C++11,
   which has neither: the size and the alignment are passed */
/* cxx-run-requires: os!=windows */
/* (its C library has no aligned_alloc) */
/* cxx-run-flags: -std=c++11 -fsized-deallocation -faligned-allocation */
#include <stddef.h>
extern "C" void *malloc(size_t);
extern "C" void free(void *);
extern "C" void *aligned_alloc(size_t, size_t);
namespace std
{
enum class align_val_t : size_t {};
}
static size_t size, alignment;
void *operator new(size_t n) { return malloc(n); }
void *operator new(size_t n, std::align_val_t a)
{
    return aligned_alloc((size_t)a, n);
}
void operator delete(void *p) noexcept { free(p); }
void operator delete(void *p, size_t n) noexcept
{
    size = n;
    free(p);
}
void operator delete(void *p, std::align_val_t) noexcept { free(p); }
void operator delete(void *p, size_t n, std::align_val_t a) noexcept
{
    size = n;
    alignment = (size_t)a;
    free(p);
}
struct alignas(64) Wide {
    int value;
};
int main()
{
    if (__cpp_sized_deallocation != 201309L || __cpp_aligned_new != 201606L)
        return 1;
    delete new int(1);
    if (size != sizeof(int) || alignment)
        return 2;
    delete new Wide{1};
    if (size != 64 || alignment != 64)
        return 3;
    return 0;
}
