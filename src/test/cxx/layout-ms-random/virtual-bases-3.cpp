// seed 1014 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
#pragma vtordisp(push,2)
struct S0 { virtual void h(); S0(const S0&)=default; };
#pragma vtordisp(pop)
struct S1 : virtual S0 { virtual void g(); S1(const S1&)=default; alignas(8) double m0; short m1:8; void* m2; };
struct S2 : S0, S1 { S2(); };
#pragma pack(push,8)
#pragma vtordisp(push,2)
struct S3 : S1, S0, virtual S2 { virtual void f(); virtual void k()=0; S3(); };
#pragma vtordisp()
#pragma pack(pop)
#pragma vtordisp(push,2)
struct S4 : S1, S2 { S4(); };
#pragma vtordisp()
struct S5 {};
#pragma vtordisp(2)
struct __declspec(align(2)) S6 : S5, virtual S0 {  };
#pragma vtordisp(pop)
struct __declspec(empty_bases) S7 : S4 { ~S7(); };
struct S8 {};
struct S9 : S6, virtual S3 { virtual ~S9(); };
struct S10 { virtual void g(); S10(const S10&)=default; int :0; float m1; [[msvc::no_unique_address]] S8 m2; };
struct S11 : S5 { virtual void h(); [[msvc::no_unique_address]] S4 m0; [[msvc::no_unique_address]] S4 m1; double m2; };
struct S12 : virtual S8 {  };
#pragma pack(push,16)
struct S13 : S8, S4, S11 { virtual void g(); int m0; };
#pragma pack(pop)
static_assert(sizeof(S0) == 8 && alignof(S0) == 8);
static_assert(sizeof(S1) == 48 && alignof(S1) == 8 && __builtin_offsetof(S1, m0) == 16 && __builtin_offsetof(S1, m2) == 32);
static_assert(sizeof(S2) == 56 && alignof(S2) == 8);
static_assert(sizeof(S3) == 120 && alignof(S3) == 8);
static_assert(sizeof(S4) == 104 && alignof(S4) == 8);
static_assert(sizeof(S5) == 1 && alignof(S5) == 1);
static_assert(sizeof(S6) == 24 && alignof(S6) == 8);
static_assert(sizeof(S7) == 104 && alignof(S7) == 8);
static_assert(sizeof(S8) == 1 && alignof(S8) == 1);
static_assert(sizeof(S9) == 136 && alignof(S9) == 8);
static_assert(sizeof(S10) == 16 && alignof(S10) == 8 && __builtin_offsetof(S10, m1) == 8 && __builtin_offsetof(S10, m2) == 8);
static_assert(sizeof(S11) == 224 && alignof(S11) == 8 && __builtin_offsetof(S11, m0) == 8 && __builtin_offsetof(S11, m1) == 112 && __builtin_offsetof(S11, m2) == 216);
static_assert(sizeof(S12) == 8 && alignof(S12) == 8);
static_assert(sizeof(S13) == 336 && alignof(S13) == 8 && __builtin_offsetof(S13, m0) == 312);
