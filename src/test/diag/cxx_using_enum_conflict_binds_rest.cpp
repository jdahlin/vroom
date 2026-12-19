//% flags -std=c++20
/* [enum.udecl]/2: each enumerator is introduced as by a using-declaration: one that
   conflicts is an error and the others are bound all the same, whatever the
   order of the enumerators (clang) */
enum class E1 { b, a };
enum class E2 { c, d };
int b;
int d;
using enum E1;
using enum E2;
int x = a;
int y = c;
