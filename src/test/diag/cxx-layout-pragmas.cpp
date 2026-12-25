//% flags --target=x86_64-pc-windows-msvc -std=c++20
/* a malformed layout pragma says so; cl.exe applies what it read of it */
#pragma pack(1) junk
struct A { char c; int i; };
#pragma pack()
#pragma pack(1
#pragma pack 1
#pragma pack(3)
#pragma pack(other)
#pragma pack(push,)
#pragma pack(pop)
struct B { char c; int i; };
static_assert(sizeof(A) == 5 && sizeof(B) == 8);
struct V { virtual void f(); int v; };
#pragma vtordisp(push, 0
struct C : virtual V { C(); void f() override; };
#pragma vtordisp(pop) junk
struct D : virtual V { D(); void f() override; };
#pragma vtordisp(3)
#pragma vtordisp(other)
#pragma vtordisp 0
#pragma vtordisp(pop)
struct E : virtual V { E(); void f() override; };
static_assert(sizeof(C) == 24 && sizeof(D) == 32 && sizeof(E) == 32);
