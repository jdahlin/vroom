/* Bit-fields, alignment attributes and empty bases with an extent of their
   own (a virtual base's vbptr is not modelled yet). */
struct HasBits { unsigned value : 3; };
struct Parent { int x; };
struct EmptyA {};
struct EmptyB {};
struct EmptyPair : EmptyA, EmptyB { int x; };
struct EmptyZero : EmptyA { EmptyA none[0]; int x; };
struct Dynamic { virtual void f(); int x; };
struct alignas(16) Overaligned { int x; };
struct MemberPointer { int Parent::*p; };
struct ContainsBits { HasBits x; };

static_assert(sizeof(HasBits) == 4 && alignof(HasBits) == 4);
static_assert(sizeof(Parent) == 4 && alignof(Parent) == 4);
static_assert(__builtin_offsetof(Parent, x) == 0);
static_assert(sizeof(EmptyA) == 1 && alignof(EmptyA) == 1);
static_assert(sizeof(EmptyB) == 1 && alignof(EmptyB) == 1);
static_assert(sizeof(EmptyPair) == 8 && alignof(EmptyPair) == 4);
static_assert(__builtin_offsetof(EmptyPair, x) == 4);
static_assert(sizeof(Dynamic) == 16 && alignof(Dynamic) == 8);
static_assert(__builtin_offsetof(Dynamic, x) == 8);
static_assert(sizeof(Overaligned) == 16 && alignof(Overaligned) == 16);
static_assert(__builtin_offsetof(Overaligned, x) == 0);
static_assert(sizeof(MemberPointer) == 4 && alignof(MemberPointer) == 4);
static_assert(__builtin_offsetof(MemberPointer, p) == 0);
static_assert(sizeof(ContainsBits) == 4 && alignof(ContainsBits) == 4);
static_assert(__builtin_offsetof(ContainsBits, x) == 0);

/* an empty base with an alignment attribute, or with a member of its own: its extent as a base is
   more than its bases' (cl.exe: x at 16, size 32; x at 2, size 3) */
struct alignas(16) AlignedEmpty {};
static_assert(sizeof(AlignedEmpty) == 16 && alignof(AlignedEmpty) == 16);
struct ExtentEmpty {};
static_assert(sizeof(ExtentEmpty) == 1 && alignof(ExtentEmpty) == 1);
struct AlignedEmptyBitField : AlignedEmpty {
    ExtentEmpty f;
    unsigned b : 1;
};
struct AlignedEmptyPair : ExtentEmpty, AlignedEmpty {};
static_assert(sizeof(AlignedEmptyPair) == 16 && alignof(AlignedEmptyPair) == 16);
struct AlignedEmptyExtent : AlignedEmptyPair {
    int x;
};
struct ExtentBaseB {};
static_assert(sizeof(ExtentBaseB) == 1 && alignof(ExtentBaseB) == 1);
struct ExtentBaseC {};
static_assert(sizeof(ExtentBaseC) == 1 && alignof(ExtentBaseC) == 1);
struct EmptyWithMember : ExtentBaseB, ExtentBaseC {
    [[msvc::no_unique_address]] ExtentEmpty e;
};
static_assert(sizeof(EmptyWithMember) == 2 && alignof(EmptyWithMember) == 1);
static_assert(__builtin_offsetof(EmptyWithMember, e) == 1);
struct EmptyWithMemberExtent : EmptyWithMember {
    char x;
};
static_assert(sizeof(EmptyWithMemberExtent) == 3 && alignof(EmptyWithMemberExtent) == 1);
static_assert(__builtin_offsetof(EmptyWithMemberExtent, x) == 2);
static_assert(sizeof(EmptyZero) == 4 && __builtin_offsetof(EmptyZero, x) == 0);
static_assert(sizeof(AlignedEmptyBitField) == 16);
static_assert(sizeof(AlignedEmptyExtent) == 32);
static_assert(__builtin_offsetof(AlignedEmptyExtent, x) == 16);
