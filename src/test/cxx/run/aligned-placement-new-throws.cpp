/* [expr.new]/27: the constructor of an object of new-extended alignment throws:
   the matching placement deallocation function gets the alignment too */
/* cxx-run-requires: os!=windows */
/* (its C library has no aligned_alloc) */
/* cxx-run-flags: -std=c++20 -fexceptions */
#include <stddef.h>
extern "C" void *malloc(size_t);
extern "C" void free(void *);
extern "C" void *aligned_alloc(size_t, size_t);
namespace std
{
enum class align_val_t : size_t {};
}
struct Tag {
    int value;
};
static size_t aligned;
static int tagged;
void *operator new(size_t n, std::align_val_t a, const Tag &)
{
    return aligned_alloc((size_t)a, n);
}
void operator delete(void *p, std::align_val_t a, const Tag &t) noexcept
{
    aligned = (size_t)a;
    tagged = t.value;
    free(p);
}
struct alignas(64) Wide {
    int value;
    Wide() { throw 7; }
};
int main()
{
    Tag tag{5};
    try {
        new (tag) Wide;
        return 1;
    } catch (int thrown) {
        if (thrown != 7)
            return 2;
    }
    if (aligned != 64 || tagged != 5)
        return 3;
    return 0;
}
