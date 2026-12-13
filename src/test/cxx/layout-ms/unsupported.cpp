/* Cases whose Microsoft object-layout rules are not implemented yet. */
struct HasBits { unsigned value : 3; };
struct Parent { int x; };
struct EmptyA {};
struct EmptyB {};
struct VirtualBase : virtual Parent { int y; };
struct EmptyPair : EmptyA, EmptyB { int x; };
struct EmptyChild : EmptyA {};
struct Mixed : EmptyA, Parent, EmptyChild { int k; };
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
// LAYOUT: record EmptyChild 1 1
// UNSUPPORTED: Mixed
// LAYOUT: record Dynamic 16 8
// LAYOUT: field Dynamic x 8
// LAYOUT: record Overaligned 16 16
// LAYOUT: field Overaligned x 0
// LAYOUT: record MemberPointer 4 4
// LAYOUT: field MemberPointer p 0
// LAYOUT: record ContainsBits 4 4
// LAYOUT: field ContainsBits x 0
