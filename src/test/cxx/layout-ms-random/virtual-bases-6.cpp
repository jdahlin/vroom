// seed 1018 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
struct S0 { virtual void h(); char m0; long long m1:23; };
struct S1 : S0 { virtual void f(); alignas(16) float m0; S0 m1; };
struct __declspec(align(32)) S2 : virtual S0 { virtual void g(); char m0; long long :8; };
struct __declspec(empty_bases) S3 : virtual S1, S2, S0 { virtual void f(); virtual void l()=0; S3(); char :0; long long m1; };
struct S4 : virtual S3, S2 { long long :0; };
#pragma pack(push,8)
#pragma vtordisp(1)
struct S5 : S3 { virtual void k()=0; };
#pragma vtordisp(pop)
#pragma pack(pop)
struct S6 { virtual void h(); short m0; short m1; };
struct S7 : virtual S1 { virtual void g(); virtual void k()=0; int m0; };
struct S8 {};
struct S9 : S2, S7, virtual S5 { float m0; };
struct S10 {};
struct S11 : virtual S6, virtual S10 { virtual void f(); };
struct S12 { virtual void f(); template<class T> S12(T); short m0:15; short m1; };
#pragma pack(push,16)
struct S13 { S13(); };
#pragma pack(pop)
static_assert(sizeof(S0) == 24 && alignof(S0) == 8 && __builtin_offsetof(S0, m0) == 8);
static_assert(sizeof(S1) == 64 && alignof(S1) == 16 && __builtin_offsetof(S1, m0) == 32 && __builtin_offsetof(S1, m1) == 40);
static_assert(sizeof(S2) == 64 && alignof(S2) == 32 && __builtin_offsetof(S2, m0) == 16);
static_assert(sizeof(S3) == 192 && alignof(S3) == 32 && __builtin_offsetof(S3, m1) == 56);
static_assert(sizeof(S4) == 224 && alignof(S4) == 32);
static_assert(sizeof(S5) == 192 && alignof(S5) == 32);
static_assert(sizeof(S6) == 16 && alignof(S6) == 8 && __builtin_offsetof(S6, m0) == 8 && __builtin_offsetof(S6, m1) == 10);
static_assert(sizeof(S7) == 96 && alignof(S7) == 16 && __builtin_offsetof(S7, m0) == 16);
static_assert(sizeof(S8) == 1 && alignof(S8) == 1);
static_assert(sizeof(S9) == 256 && alignof(S9) == 32 && __builtin_offsetof(S9, m0) == 56);
static_assert(sizeof(S10) == 1 && alignof(S10) == 1);
static_assert(sizeof(S11) == 32 && alignof(S11) == 8);
static_assert(sizeof(S12) == 16 && alignof(S12) == 8 && __builtin_offsetof(S12, m1) == 10);
static_assert(sizeof(S13) == 1 && alignof(S13) == 1);
