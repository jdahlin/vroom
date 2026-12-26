// seed 1023 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
struct __declspec(empty_bases) S0 { double m0; };
struct S1 : S0 { S1(const S1&)=default; long long m0; S0 m1; short m2; };
struct S2 : S1 { ~S2(); int m0; double m1[3]; int m2; };
struct S3 { virtual void g(); S3(); void* m0[3]; int :0; };
struct S4 : virtual S3, virtual S2, S0 { virtual void h(); S4(const S4&)=default; int m0; double m1; int m2:29; };
struct S5 : virtual S3, S4 { virtual void f(); S5(const S5&)=default; char m0; };
struct S6 : virtual S5, virtual S4 {  };
#pragma pack(push,8)
struct S7 : S6, S0 { virtual void g(); S7(); S6 m0; char m1:5; long long m2:13; };
#pragma pack(pop)
struct S8 : S5 { virtual void h(); S8(); void* m0; };
struct S9 : S3, S5, virtual S4 { virtual void l()=0; };
#pragma pack(push,16)
struct S10 : virtual S0 { ~S10(); void* m0; short m1; };
#pragma pack(pop)
struct S11 { virtual void h(); long long m0; };
struct S12 {};
struct S13 {  };
static_assert(sizeof(S0) == 8 && alignof(S0) == 8 && __builtin_offsetof(S0, m0) == 0);
static_assert(sizeof(S1) == 32 && alignof(S1) == 8 && __builtin_offsetof(S1, m0) == 8 && __builtin_offsetof(S1, m1) == 16 && __builtin_offsetof(S1, m2) == 24);
static_assert(sizeof(S2) == 72 && alignof(S2) == 8 && __builtin_offsetof(S2, m0) == 32 && __builtin_offsetof(S2, m1) == 40 && __builtin_offsetof(S2, m2) == 64);
static_assert(sizeof(S3) == 32 && alignof(S3) == 8 && __builtin_offsetof(S3, m0) == 8);
static_assert(sizeof(S4) == 152 && alignof(S4) == 8 && __builtin_offsetof(S4, m0) == 24 && __builtin_offsetof(S4, m1) == 32);
static_assert(sizeof(S5) == 160 && alignof(S5) == 8 && __builtin_offsetof(S5, m0) == 48);
static_assert(sizeof(S6) == 216 && alignof(S6) == 8);
static_assert(sizeof(S7) == 464 && alignof(S7) == 8 && __builtin_offsetof(S7, m0) == 16);
static_assert(sizeof(S8) == 168 && alignof(S8) == 8 && __builtin_offsetof(S8, m0) == 56);
static_assert(sizeof(S9) == 240 && alignof(S9) == 8);
static_assert(sizeof(S10) == 32 && alignof(S10) == 8 && __builtin_offsetof(S10, m0) == 8 && __builtin_offsetof(S10, m1) == 16);
static_assert(sizeof(S11) == 16 && alignof(S11) == 8 && __builtin_offsetof(S11, m0) == 8);
static_assert(sizeof(S12) == 1 && alignof(S12) == 1);
static_assert(sizeof(S13) == 1 && alignof(S13) == 1);
