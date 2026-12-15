// #pragma pack(push, label, N) and pack(pop, label): pop to the labelled entry.

/* the class layout of the two ABIs: Itanium's value, the Microsoft one's */
#ifdef _WIN32
#define ABI(itanium, microsoft) microsoft
#else
#define ABI(itanium, microsoft) itanium
#endif
#pragma pack(push, outer, 1)
struct A { char c; int i; };
#pragma pack(push, 2)
struct B { char c; int i; };
#pragma pack(push, inner)
#pragma pack(4)
struct C { char c; long l; };
#pragma pack(pop, outer)
struct D { char c; int i; };
#pragma pack(push, 1)
#pragma pack(push, 8)
#pragma pack(pop)
struct E { char c; int i; };
#pragma pack()
struct F { char c; int i; };
// any integer spelling is a value; labels are their exact spelling; an explicit
// 0 after a pop is the default
#pragma pack(0x2)
struct G { char c; int i; };
#pragma pack(1u)
struct H { char c; int i; };
#pragma pack()
#pragma pack(push, afgyb, 1)
#pragma pack(push, cbcdh, 2)
#pragma pack(pop, afgyb)
struct I { char c; int i; };
#pragma pack(4)
#pragma pack(push, 1)
#pragma pack(pop, 0)
struct J { char c; double d; };
#pragma pack()
static_assert(sizeof(G) == 6 && sizeof(H) == 5);
static_assert(sizeof(I) == 8, "afgyb and cbcdh hash alike but are two labels");
static_assert(sizeof(J) == 16, "pop, 0 is the default packing");
static_assert(sizeof(A) == 5 && sizeof(B) == 6 && sizeof(C) == ABI(12, 8));
static_assert(sizeof(D) == 8, "pop, outer restores the state before outer");
static_assert(sizeof(E) == 5 && sizeof(F) == 8);

int main()
{
    return 0;
}
