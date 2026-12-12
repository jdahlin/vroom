/* Cases whose Microsoft object-layout rules are not implemented yet. */
struct HasBits { unsigned value : 3; };
struct Parent { int x; };
struct EmptyA {};
struct EmptyB {};
struct VirtualBase : virtual Parent { int y; };
struct EmptyPair : EmptyA, EmptyB { int x; };
struct Dynamic { virtual void f(); int x; };
struct alignas(16) Overaligned { int x; };
struct MemberPointer { int Parent::*p; };
struct ContainsBits { HasBits x; };

// UNSUPPORTED: HasBits
// LAYOUT: record Parent 4 4
// LAYOUT: field Parent x 0
// LAYOUT: record EmptyA 1 1
// LAYOUT: record EmptyB 1 1
// UNSUPPORTED: VirtualBase
// UNSUPPORTED: EmptyPair
// UNSUPPORTED: Dynamic
// UNSUPPORTED: Overaligned
// UNSUPPORTED: MemberPointer
// UNSUPPORTED: ContainsBits
