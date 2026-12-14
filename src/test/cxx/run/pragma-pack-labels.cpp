// #pragma pack(push, label, N) and pack(pop, label): pop to the labelled entry.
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
static_assert(sizeof(A) == 5 && sizeof(B) == 6 && sizeof(C) == 12);
static_assert(sizeof(D) == 8, "pop, outer restores the state before outer");
static_assert(sizeof(E) == 5 && sizeof(F) == 8);

int main()
{
    return 0;
}
