// seed 1016 of random hierarchies with virtual bases, vtordisps, packing, empty_bases and overlapping members;
// the static_asserts hold what cl.exe 19.52 gives (/d1reportAllClassLayout).
struct S0 { S0(const S0&)=default; double m0; long long :35; };
struct S1 : S0 { virtual void f(); virtual ~S1(); short m0:12; };
struct S2 : virtual S0 { virtual void f(); short m0; };
struct S3 : S1 { virtual void g(); char m0; S2 m1; };
struct S4 : virtual S2 {  };
struct S5 : virtual S0 {  };
#pragma pack(push,4)
struct S6 { S2 m0; };
#pragma pack(pop)
struct S7 : virtual S6, S5 { virtual void f(); S7(); char m0; };
struct S8 {  };
#pragma pack(push,16)
struct S9 : S3 { virtual void g(); };
#pragma pack(pop)
struct S10 : S7 { S10(); double m0; float m1; double m2; };
#pragma vtordisp(push,2)
struct S11 : virtual S0, S10, virtual S2 { virtual void k()=0; };
#pragma vtordisp(pop)
#pragma vtordisp(push,0)
struct S12 : virtual S10 {  };
#pragma vtordisp(pop)
struct S13 : S11, virtual S10 { S13(); };
static_assert(sizeof(S0) == 16 && alignof(S0) == 8 && __builtin_offsetof(S0, m0) == 0);
static_assert(sizeof(S1) == 32 && alignof(S1) == 8);
static_assert(sizeof(S2) == 40 && alignof(S2) == 8 && __builtin_offsetof(S2, m0) == 16);
static_assert(sizeof(S3) == 80 && alignof(S3) == 8 && __builtin_offsetof(S3, m0) == 32 && __builtin_offsetof(S3, m1) == 40);
static_assert(sizeof(S4) == 48 && alignof(S4) == 8);
static_assert(sizeof(S5) == 24 && alignof(S5) == 8);
static_assert(sizeof(S6) == 40 && alignof(S6) == 4 && __builtin_offsetof(S6, m0) == 0);
static_assert(sizeof(S7) == 80 && alignof(S7) == 8 && __builtin_offsetof(S7, m0) == 16);
static_assert(sizeof(S8) == 1 && alignof(S8) == 1);
static_assert(sizeof(S9) == 80 && alignof(S9) == 8);
static_assert(sizeof(S10) == 104 && alignof(S10) == 8 && __builtin_offsetof(S10, m0) == 24 && __builtin_offsetof(S10, m1) == 32 && __builtin_offsetof(S10, m2) == 40);
static_assert(sizeof(S11) == 136 && alignof(S11) == 8);
static_assert(sizeof(S12) == 112 && alignof(S12) == 8);
static_assert(sizeof(S13) == 184 && alignof(S13) == 8);
