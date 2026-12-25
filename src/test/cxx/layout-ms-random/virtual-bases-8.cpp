// seed 1024 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
struct S0 { virtual void h(); void* m0; };
struct S1 : virtual S0 { virtual void f(); };
#pragma vtordisp(2)
struct S2 : S0, S1 { S2(); };
#pragma vtordisp(pop)
struct S3 : S0, virtual S2 { virtual void h(); };
struct S4 : S2, virtual S0, virtual S1 { S4(); [[msvc::no_unique_address]] S3 m0; int m1; };
#pragma pack(push,2)
struct S5 { S5(); double m0; };
#pragma pack(pop)
struct S6 : S1, virtual S5 { virtual void f(); S6(); int m0:8; char m1; int m2; };
struct S7 : S3, S2 { virtual void g(); char m0; short m1; int m2; };
#pragma pack(push,16)
struct __declspec(empty_bases) S8 : S6, virtual S3 {  };
#pragma pack(pop)
struct S9 { template<class T> S9(T); long long m0; S3 m1; };
struct S10 : virtual S4 { S10(); };
struct S11 : S5 { virtual void g(); int m0[3]; };
struct S12 : virtual S10, S9 { virtual void k()=0; };
struct S13 : virtual S0, S4 { virtual void h(); S13(); double m0; };
static_assert(sizeof(S0) == 16 && alignof(S0) == 8 && __builtin_offsetof(S0, m0) == 8);
static_assert(sizeof(S1) == 32 && alignof(S1) == 8);
static_assert(sizeof(S2) == 56 && alignof(S2) == 8);
static_assert(sizeof(S3) == 88 && alignof(S3) == 8);
static_assert(sizeof(S4) == 176 && alignof(S4) == 8 && __builtin_offsetof(S4, m0) == 32 && __builtin_offsetof(S4, m1) == 120);
static_assert(sizeof(S5) == 8 && alignof(S5) == 2 && __builtin_offsetof(S5, m0) == 0);
static_assert(sizeof(S6) == 64 && alignof(S6) == 8 && __builtin_offsetof(S6, m1) == 20 && __builtin_offsetof(S6, m2) == 24);
static_assert(sizeof(S7) == 128 && alignof(S7) == 8 && __builtin_offsetof(S7, m0) == 56 && __builtin_offsetof(S7, m1) == 58 && __builtin_offsetof(S7, m2) == 60);
static_assert(sizeof(S8) == 136 && alignof(S8) == 8);
static_assert(sizeof(S9) == 96 && alignof(S9) == 8 && __builtin_offsetof(S9, m0) == 0 && __builtin_offsetof(S9, m1) == 8);
static_assert(sizeof(S10) == 192 && alignof(S10) == 8);
static_assert(sizeof(S11) == 32 && alignof(S11) == 8 && __builtin_offsetof(S11, m0) == 16);
static_assert(sizeof(S12) == 304 && alignof(S12) == 8);
static_assert(sizeof(S13) == 184 && alignof(S13) == 8 && __builtin_offsetof(S13, m0) == 128);
