/* MinGW's bit-fields: as with ms_struct, without its warning for a base class */
/* diag-vxx-flags: -std=c++20 -target x86_64-w64-mingw32 */
struct A { int a : 4; char b : 4; };
struct Base { int x : 3; };
struct B : Base { char c; int a : 4; char b : 4; };
struct __attribute__((gcc_struct)) C { int a : 4; char b : 4; };
static_assert(sizeof(A) == 8 && sizeof(B) == 16 && sizeof(C) == 4);
static_assert(sizeof(A) == 4);
