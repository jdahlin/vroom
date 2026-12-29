/* [expr.delete]/10 with -fno-sized-deallocation and -fno-aligned-allocation in
   C++20: neither the size nor the alignment is passed */
/* cxx-run-flags: -std=c++20 -fno-sized-deallocation -fno-aligned-allocation */
#include <stdlib.h>
namespace std
{
enum class align_val_t : size_t {};
}
#if defined __cpp_sized_deallocation || defined __cpp_aligned_new
#error the options take the macros back
#endif
static int plain, other;
void *operator new(size_t n) { return malloc(n); }
void operator delete(void *p) noexcept
{
    plain++;
    free(p);
}
void operator delete(void *p, size_t) noexcept
{
    other++;
    free(p);
}
void operator delete(void *p, std::align_val_t) noexcept
{
    other++;
    free(p);
}
void operator delete(void *p, size_t, std::align_val_t) noexcept
{
    other++;
    free(p);
}
struct alignas(64) Wide {
    int value;
};
int main()
{
    delete new int(1);
    delete new Wide;
    if (plain != 2 || other)
        return 1;
    return 0;
}
