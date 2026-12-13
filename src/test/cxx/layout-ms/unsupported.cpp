/* Cases whose Microsoft object-layout rules are not implemented yet. */
struct HasBits { unsigned value : 3; };
struct Parent { int x; };
struct EmptyA {};
struct EmptyB {};
struct VirtualBase : virtual Parent { int y; };
struct EmptyPair : EmptyA, EmptyB { int x; };
struct EmptyZero : EmptyA { EmptyA none[0]; int x; };
struct Dynamic { virtual void f(); int x; };
struct alignas(16) Overaligned { int x; };
struct MemberPointer { int Parent::*p; };
struct ContainsBits { HasBits x; };

// LAYOUT: record HasBits 4 4
// LAYOUT: field HasBits value 0
// LAYOUT: record Parent 4 4
// LAYOUT: field Parent x 0
// LAYOUT: record EmptyA 1 1
// LAYOUT: record EmptyB 1 1
// UNSUPPORTED: VirtualBase
// LAYOUT: record EmptyPair 8 4
// LAYOUT: field EmptyPair x 4
// UNSUPPORTED: EmptyZero
// LAYOUT: record Dynamic 16 8
// LAYOUT: field Dynamic x 8
// LAYOUT: record Overaligned 16 16
// LAYOUT: field Overaligned x 0
// LAYOUT: record MemberPointer 4 4
// LAYOUT: field MemberPointer p 0
// LAYOUT: record ContainsBits 4 4
// LAYOUT: field ContainsBits x 0

/* an empty base with an alignment attribute, or with a member of its own: its extent as a base is
   more than its bases' (cl.exe: x at 16, size 32; x at 2, size 3), not modelled, so refused */
struct alignas(16) AlignedEmpty {};
// LAYOUT: record AlignedEmpty 16 16
struct ExtentEmpty {};
// LAYOUT: record ExtentEmpty 1 1
struct AlignedEmptyBitField : AlignedEmpty {
    ExtentEmpty f;
    unsigned b : 1;
};
// UNSUPPORTED: AlignedEmptyBitField
struct AlignedEmptyPair : ExtentEmpty, AlignedEmpty {};
// LAYOUT: record AlignedEmptyPair 16 16
struct AlignedEmptyExtent : AlignedEmptyPair {
    int x;
};
// UNSUPPORTED: AlignedEmptyExtent
struct ExtentBaseB {};
// LAYOUT: record ExtentBaseB 1 1
struct ExtentBaseC {};
// LAYOUT: record ExtentBaseC 1 1
struct EmptyWithMember : ExtentBaseB, ExtentBaseC {
    [[msvc::no_unique_address]] ExtentEmpty e;
};
// LAYOUT: record EmptyWithMember 2 1
// LAYOUT: field EmptyWithMember e 1
struct EmptyWithMemberExtent : EmptyWithMember {
    char x;
};
// LAYOUT: record EmptyWithMemberExtent 3 1
// LAYOUT: field EmptyWithMemberExtent base:EmptyWithMember 0
// LAYOUT: field EmptyWithMemberExtent x 2
