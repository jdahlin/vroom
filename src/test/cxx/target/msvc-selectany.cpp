// [ext:microsoft_declspec] selectany on the Microsoft ABI: a COMDAT definition
// (the UCRT's wchar.h defines _Avx2WmemEnabledWeakValue this way in every
// translation unit; plain .globl objects are a duplicate symbol at link time).
__declspec(selectany) int zero = 0;
__declspec(selectany) int five = 5;
__declspec(selectany) extern const int seven = 7;
// a selectany constant is still usable in constant expressions (clang; GNU weak is not)
static_assert(seven == 7, "");
struct S { __declspec(selectany) static int x; };
int S::x = 1;
int *p = &S::x;
