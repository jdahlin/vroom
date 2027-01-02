//% skip when=os:windows why=an enumeration without a base is an int there, packed or not
/* packed enumerations take the smallest type of their values; large
   alignments; an explicit specialization constexpr where its template is
   not */
#include <stdio.h>

enum __attribute__((packed)) Small { A, B = 200 };
enum __attribute__((packed)) Signed { C = -1, D = 200 };
enum __attribute__((packed)) Word { E = 65536 };
struct Holds {
    Small a;
    Signed b;
    Word c;
};
template <class T> T twice(T v)
{
    return v + v;
}
template <> constexpr int twice(int v)
{
    return 2 * v;
}
static_assert(twice(4) == 8);
struct alignas(1 << 16) Far {
};
static_assert(alignof(Far) == 1 << 16);
alignas(1 << 12) int aligned = 7;

int main()
{
    Holds h{B, C, E};
    printf("%zu %zu %zu %zu\n", sizeof(Small), sizeof(Signed), sizeof(Word),
           sizeof(Holds));
    printf("%d %d %d %d\n", h.a, h.b, h.c, twice(21));
    printf("%d %d\n", int((__UINTPTR_TYPE__)&aligned % (1 << 12)), aligned);
    return 0;
}
