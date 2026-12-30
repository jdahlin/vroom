// [temp.arg.nontype]: the address of a subobject as a template argument: a base, a member, an
// element, a place past the end; in an object of class type and in a union's member too
struct Ba { int a; int b[2]; };
struct Bb { int c; };
struct S : Ba, Bb { int d; } fake;
struct D { S s; } derived;
int table[3][2], array[4], x;
template <const int *P> void f() {}
template <int *P> void g() {}
template <const int &R> void h() {}
template <class T> struct W { T first, last; };
template <auto V> void v() {}
template <int *P> void read() {}
union U { int i; float f; } u;
void use()
{
    f<&fake.a>();
    f<&fake.b[1]>();
    f<&fake.c>();
    f<&derived.s.d>();
    g<&table[1][0]>();
    g<&array[3]>();
    g<&x + 1>();
    h<array[2]>();
    v<W<const int *>{&fake.a, &x}>();
    read<&u.i>();
}
// MANGLE: ??$f@$661?derived@@3UD@@As@@d@@@@YAXXZ
// MANGLE: ??$f@$661?fake@@3US@@ABa@@a@@@@YAXXZ
// MANGLE: ??$f@$661?fake@@3US@@ABb@@c@@@@YAXXZ
// MANGLE: ??$f@$C661?fake@@3US@@ABa@@b@@00@@@YAXXZ
// MANGLE: ??$g@$5E?x@@3HA@@@YAXXZ
// MANGLE: ??$g@$C1?array@@3PAHA02@@@YAXXZ
// MANGLE: ??$g@$CC1?table@@3PAY01HA00@0A@@@@YAXXZ
// MANGLE: ??$h@$C1?array@@3PAHA01@@@YAXXZ
// MANGLE: ??$read@$61?u@@3TU@@Ai@@@@YAXXZ
// MANGLE: ??$v@$2U?$W@PEBH@@PEBH566E?fake@@3US@@ABa@@a@@@PEBHE?x@@3HA@@@YAXXZ
