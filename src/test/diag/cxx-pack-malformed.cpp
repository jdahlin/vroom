/* [impl.clang]: a malformed #pragma pack is ignored whole; its operands are
   macro-expanded */
#define TWO 2
#define SAVED push, TWO
#pragma pack(SAVED)
struct A { char c; int i; };
#pragma pack(1) junk
#pragma pack(push, 3)
struct B { char c; int i; };
#pragma pack(pop)
struct C { char c; int i; };
#pragma pack(0)
#pragma pack
#pragma pack(1
struct D { char c; int i; };
static_assert(sizeof(A) == 6 && sizeof(B) == 6 && sizeof(C) == 8 && sizeof(D) == 8, "");
/* [lex.icon]: any integer-suffix; a keyword is no label */
#pragma pack(push, 1zu)
struct E { char c; int i; };
#pragma pack(pop)
#pragma pack(push, int, 1)
struct F { char c; int i; };
static_assert(sizeof(E) == 5 && sizeof(F) == 8, "");
