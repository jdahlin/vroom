//% skip when=os:windows why=its layout of bit-fields is ms_struct already
// [ext:gnu_attributes] ms_struct: bit-fields share a unit only with ones whose
// type has the same size; gcc_struct and #pragma ms_struct.  Sizes are clang's.
#include <string.h>

struct __attribute__((ms_struct)) A { int a : 4; char b : 4; };
struct B { int a : 4; char b : 4; } __attribute__((ms_struct));
struct Plain { int a : 4; char b : 4; };
#pragma ms_struct on
struct C { char c; int a : 20; int b : 12; unsigned d : 3; short e : 9; };
struct __attribute__((gcc_struct)) D { int a : 4; char b : 4; };
union E { int a : 3; char : 0; };
#pragma ms_struct reset
struct F { char c; int : 0; char d; };
template <class T> struct __attribute__((ms_struct)) G { T a : 4; signed char b : 4; };
struct __attribute__((ms_struct, packed)) H { char c; int a : 20; short b : 3; };
#pragma pack(2)
struct __attribute__((ms_struct)) I { char c; int a : 20; long long b : 40; };
#pragma pack()
typedef double Loose __attribute__((aligned(2)));
struct __attribute__((ms_struct)) J { char c; Loose d; };

static_assert(sizeof(A) == 8 && sizeof(B) == 8 && sizeof(Plain) == 4);
static_assert(sizeof(D) == 4 && sizeof(G<int>) == 8 && sizeof(G<char>) == 1);
static_assert(sizeof(J) == 16 && alignof(J) == 8);

int main()
{
    C c{.c = 1, .a = -5, .b = 7, .d = 5, .e = -3};
    if (c.a != -5 || c.b != 7 || c.d != 5 || c.e != -3)
        return 1;
    unsigned char bytes[sizeof(C)];
    memcpy(bytes, &c, sizeof c);
    /* (the other bits of a unit are padding) the unit of a and b at 4, that of d at 8, of e at 12 */
    if (sizeof(C) != 16 || bytes[4] != 0xfb || (bytes[8] & 7) != 5 ||
        bytes[12] != 0xfd)
        return 2;
    G<int> g{.a = 3, .b = -2};
    memcpy(bytes, &g, sizeof g);
    if ((bytes[0] & 15) != 3 || (bytes[4] & 15) != 14)
        return 3;
    H h{.c = 1, .a = 2, .b = 3};
    memcpy(bytes, &h, sizeof h);
    if (sizeof(H) != 7 || bytes[1] != 2 || (bytes[5] & 7) != 3)
        return 4;
    I i{.c = 1, .a = 2, .b = 3};
    memcpy(bytes, &i, sizeof i);
    if (sizeof(I) != 14 || bytes[2] != 2 || bytes[6] != 3)
        return 5;
    return 0;
}
