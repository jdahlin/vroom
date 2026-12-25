/* Virtual bases: the vbptr after the last base that is not virtual, shared with a base that has one,
   the virtual bases behind the members, each vtordisp before its base.  (cl.exe 19.52 agrees.) */
struct A { int a; };
struct V { virtual void f(); int v; };
struct Empty {};

/* a vbptr of its own, first or behind the bases */
struct First : virtual A { int x; };
static_assert(sizeof(First) == 24 && alignof(First) == 8);
static_assert(__builtin_offsetof(First, x) == 8);
struct BehindBase : A, virtual Empty { int x; };
static_assert(sizeof(BehindBase) == 24 && __builtin_offsetof(BehindBase, x) == 16);
struct BehindPointer : virtual A { virtual void g(); int x; };
static_assert(sizeof(BehindPointer) == 32 && __builtin_offsetof(BehindPointer, x) == 16);

/* a base's vbptr serves the class; two have one each */
struct Shares : First, virtual V { int y; };
static_assert(sizeof(Shares) == 48 && __builtin_offsetof(Shares, y) == 16);
struct Other : virtual A { int x; };
struct Diamond : First, Other { int y; };
static_assert(sizeof(Diamond) == 48 && __builtin_offsetof(Diamond, y) == 32);

/* a vtordisp: a virtual function overridden and a constructor or destructor written */
struct Overrides : virtual V { void f() override; };
static_assert(sizeof(Overrides) == 24);
struct Displaced : virtual V { Displaced(); void f() override; };
static_assert(sizeof(Displaced) == 32);
struct Inherits : Displaced { int z; };
static_assert(sizeof(Inherits) == 40 && __builtin_offsetof(Inherits, z) == 8);

/* #pragma vtordisp: 0 none, 2 for every virtual base with a virtual function */
#pragma vtordisp(push, 0)
struct Never : virtual V { Never(); void f() override; };
#pragma vtordisp(2)
struct Always : virtual V {};
#pragma vtordisp(pop)
struct Again : virtual V { Again(); void f() override; };
static_assert(sizeof(Never) == 24);
static_assert(sizeof(Always) == 32);
static_assert(sizeof(Again) == 32);
#pragma vtordisp(off)
struct Off : virtual V { Off(); void f() override; };
#pragma vtordisp(on)
struct On : virtual V { On(); void f() override; };
static_assert(sizeof(Off) == 24 && sizeof(On) == 32);

/* each instantiation has its template's */
#pragma vtordisp(push, 0)
template <class T> struct NeverOf : virtual V { NeverOf(); void f() override; T t; };
#pragma vtordisp(pop)
static_assert(sizeof(NeverOf<int>) == 32);
template <class T> struct DisplacedOf : virtual V { DisplacedOf(); void f() override; T t; };
static_assert(sizeof(DisplacedOf<int>) == 40);

/* an aligned virtual base, and #pragma pack */
struct alignas(16) Aligned { int a; };
struct OfAligned : virtual Aligned { char c; };
static_assert(sizeof(OfAligned) == 32 && alignof(OfAligned) == 16);
#pragma pack(push, 1)
struct Packed : virtual V { char c; virtual void g(); double d; };
struct PackedPointer { virtual void f(); char c; int i; };
#pragma pack(pop)
static_assert(sizeof(Packed) == 41 && alignof(Packed) == 1);
static_assert(__builtin_offsetof(Packed, c) == 16 && __builtin_offsetof(Packed, d) == 17);
static_assert(sizeof(PackedPointer) == 13 && __builtin_offsetof(PackedPointer, i) == 9);

/* (cl's, not clang's: the class asks 2 of an alignment, not its int's 4) */
struct __declspec(align(2)) AsksTwo { int x; };
#pragma pack(push, 2)
struct OfAsksTwo { char c; AsksTwo s; };
#pragma pack(pop)
static_assert(sizeof(OfAsksTwo) == 6 && __builtin_offsetof(OfAsksTwo, s) == 2);
