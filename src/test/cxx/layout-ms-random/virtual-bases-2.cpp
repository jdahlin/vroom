// seed 1006 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
#pragma vtordisp(1)
struct S0 {  };
#pragma vtordisp(pop)
#pragma pack(push,1)
struct S1 { virtual void l()=0; };
#pragma pack(pop)
#pragma vtordisp(2)
struct S2 : S0, virtual S1 { S2(); };
#pragma vtordisp(pop)
struct S3 : S0 { virtual ~S3(); long long m0[3]; };
struct __declspec(empty_bases) S4 { S4(); short m0:3; char m1:6; };
struct S5 : S0 { virtual void g(); [[msvc::no_unique_address]] S4 m0; };
struct S6 : S2, virtual S0 { virtual void l()=0; virtual ~S6(); char m0; };
struct S7 { alignas(16) char m0[3]; long long m1; };
struct S8 {};
struct S9 : virtual S0, S7 { S9(); void* m0; int m1; };
struct S10 : S3 { virtual void f(); };
struct S11 {};
#pragma pack(push,4)
struct S12 { virtual void g(); S12(const S12&)=default; long long m0:22; int m1; };
#pragma pack(pop)
struct S13 : S8 { long long m0; double m1; long long m2:3; };
static_assert(sizeof(S0) == 1 && alignof(S0) == 1);
static_assert(sizeof(S1) == 8 && alignof(S1) == 1);
static_assert(sizeof(S2) == 24 && alignof(S2) == 8);
static_assert(sizeof(S3) == 32 && alignof(S3) == 8 && __builtin_offsetof(S3, m0) == 8);
static_assert(sizeof(S4) == 4 && alignof(S4) == 2);
static_assert(sizeof(S5) == 16 && alignof(S5) == 8 && __builtin_offsetof(S5, m0) == 8);
static_assert(sizeof(S6) == 40 && alignof(S6) == 8 && __builtin_offsetof(S6, m0) == 16);
static_assert(sizeof(S7) == 16 && alignof(S7) == 16 && __builtin_offsetof(S7, m0) == 0 && __builtin_offsetof(S7, m1) == 8);
static_assert(sizeof(S8) == 1 && alignof(S8) == 1);
static_assert(sizeof(S9) == 48 && alignof(S9) == 16 && __builtin_offsetof(S9, m0) == 32 && __builtin_offsetof(S9, m1) == 40);
static_assert(sizeof(S10) == 32 && alignof(S10) == 8);
static_assert(sizeof(S11) == 1 && alignof(S11) == 1);
static_assert(sizeof(S12) == 20 && alignof(S12) == 4 && __builtin_offsetof(S12, m1) == 16);
static_assert(sizeof(S13) == 24 && alignof(S13) == 8 && __builtin_offsetof(S13, m0) == 0 && __builtin_offsetof(S13, m1) == 8);
