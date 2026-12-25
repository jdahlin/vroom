// seed 1015 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
struct S0 { template<class T> S0(T); float m0[3]; };
#pragma pack(push,8)
struct S1 : virtual S0 { virtual void g(); S1(); double m0; short m1[3]; };
#pragma pack(pop)
struct __declspec(empty_bases) S2 : S0 { S2(); };
struct S3 : S0, S1, virtual S2 { virtual void h(); template<class T> S3(T); short m0; char m1:4; S2 m2[2]; };
#pragma pack(push,16)
struct S4 : S0 { virtual void h(); S4(const S4&)=default; long long m0; int m1:17; long long m2; };
#pragma pack(pop)
#pragma vtordisp(push,0)
struct S5 : virtual S2 { short m0; char m1:4; int m2; };
#pragma vtordisp()
#pragma pack(push,1)
struct S6 : virtual S1 { virtual void g(); virtual ~S6(); void* m0; S2 m1; int m2:16; };
#pragma pack(pop)
struct S7 : S2, S1 { S7(); };
struct S8 : virtual S0, virtual S2 { virtual void k()=0; };
struct S9 : S4 { virtual ~S9(); };
#pragma pack(push,1)
struct S10 : S3, virtual S1 { float m0; float m1; void* m2; };
#pragma pack(pop)
#pragma vtordisp(0)
struct S11 : S10 { S11(); char m0:4; };
#pragma vtordisp(pop)
struct S12 : S7, S11 { template<class T> S12(T); int m0:24; double m1; };
struct __declspec(align(8)) S13 { virtual void f(); S13(); [[msvc::no_unique_address]] S4 m0; };
static_assert(sizeof(S0) == 12 && alignof(S0) == 4 && __builtin_offsetof(S0, m0) == 0);
static_assert(sizeof(S1) == 48 && alignof(S1) == 8 && __builtin_offsetof(S1, m0) == 16 && __builtin_offsetof(S1, m1) == 24);
static_assert(sizeof(S2) == 12 && alignof(S2) == 4);
static_assert(sizeof(S3) == 96 && alignof(S3) == 8 && __builtin_offsetof(S3, m0) == 44 && __builtin_offsetof(S3, m2) == 48);
static_assert(sizeof(S4) == 48 && alignof(S4) == 8 && __builtin_offsetof(S4, m0) == 24 && __builtin_offsetof(S4, m2) == 40);
static_assert(sizeof(S5) == 32 && alignof(S5) == 8 && __builtin_offsetof(S5, m0) == 8 && __builtin_offsetof(S5, m2) == 12);
static_assert(sizeof(S6) == 88 && alignof(S6) == 1 && __builtin_offsetof(S6, m0) == 16 && __builtin_offsetof(S6, m1) == 24);
static_assert(sizeof(S7) == 64 && alignof(S7) == 8);
static_assert(sizeof(S8) == 40 && alignof(S8) == 8);
static_assert(sizeof(S9) == 48 && alignof(S9) == 8);
static_assert(sizeof(S10) == 144 && alignof(S10) == 1 && __builtin_offsetof(S10, m0) == 72 && __builtin_offsetof(S10, m1) == 76 && __builtin_offsetof(S10, m2) == 80);
static_assert(sizeof(S11) == 152 && alignof(S11) == 8);
static_assert(sizeof(S12) == 208 && alignof(S12) == 8 && __builtin_offsetof(S12, m1) == 144);
static_assert(sizeof(S13) == 56 && alignof(S13) == 8 && __builtin_offsetof(S13, m0) == 8);
