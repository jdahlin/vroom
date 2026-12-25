// seed 1005 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
struct S0 { int m0; };
#pragma vtordisp(0)
struct S1 : virtual S0 { void* m0; [[msvc::no_unique_address]] S0 m1; double m2[3]; };
#pragma vtordisp(pop)
struct S2 : S0, S1 { virtual void f(); S2(); int m0; void* m1; };
#pragma vtordisp(push,2)
struct S3 : S0, S1, virtual S2 { S3(); S0 m0; char m1; short m2:13; };
#pragma vtordisp(pop)
struct S4 : S1, S2 {  };
struct S5 : virtual S2, S0 { S5(); };
struct S6 : S0, virtual S1 { virtual void k()=0; ~S6(); };
struct S7 : S5, S4 { virtual void h(); S7(); S2 m0; S1 m1; };
struct S8 : S5, S1 { virtual ~S8(); };
struct S9 : virtual S2, S3, S1 { [[msvc::no_unique_address]] S0 m0; float m1[3]; };
struct S10 : S3, virtual S4, virtual S6 { virtual void k()=0; S10(); };
struct __declspec(align(32)) __declspec(empty_bases) S11 : S2, S1, S0 { int m0; int m1; };
#pragma vtordisp(0)
struct S12 { S12(const S12&)=default; short m0[3]; double m1; };
#pragma vtordisp()
struct S13 : S4, S10 { virtual void f(); template<class T> S13(T); void* m0; };
static_assert(sizeof(S0) == 4 && alignof(S0) == 4 && __builtin_offsetof(S0, m0) == 0);
static_assert(sizeof(S1) == 56 && alignof(S1) == 8 && __builtin_offsetof(S1, m0) == 8 && __builtin_offsetof(S1, m1) == 16 && __builtin_offsetof(S1, m2) == 24);
static_assert(sizeof(S2) == 88 && alignof(S2) == 8 && __builtin_offsetof(S2, m0) == 64 && __builtin_offsetof(S2, m1) == 72);
static_assert(sizeof(S3) == 152 && alignof(S3) == 8 && __builtin_offsetof(S3, m0) == 56 && __builtin_offsetof(S3, m1) == 60);
static_assert(sizeof(S4) == 136 && alignof(S4) == 8);
static_assert(sizeof(S5) == 104 && alignof(S5) == 8);
static_assert(sizeof(S6) == 80 && alignof(S6) == 8);
static_assert(sizeof(S7) == 376 && alignof(S7) == 8 && __builtin_offsetof(S7, m0) == 144 && __builtin_offsetof(S7, m1) == 232);
static_assert(sizeof(S8) == 160 && alignof(S8) == 8);
static_assert(sizeof(S9) == 216 && alignof(S9) == 8 && __builtin_offsetof(S9, m0) == 112 && __builtin_offsetof(S9, m1) == 116);
static_assert(sizeof(S10) == 352 && alignof(S10) == 8);
static_assert(sizeof(S11) == 160 && alignof(S11) == 32 && __builtin_offsetof(S11, m0) == 132 && __builtin_offsetof(S11, m1) == 136);
static_assert(sizeof(S12) == 16 && alignof(S12) == 8 && __builtin_offsetof(S12, m0) == 0 && __builtin_offsetof(S12, m1) == 8);
static_assert(sizeof(S13) == 496 && alignof(S13) == 8 && __builtin_offsetof(S13, m0) == 192);
