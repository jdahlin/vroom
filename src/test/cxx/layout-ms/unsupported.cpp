/* Cases whose Microsoft object-layout rules are not implemented yet. */
struct HasBits { unsigned value : 3; };
struct Parent { int x; };
struct Derived : Parent { int y; };
struct Dynamic { virtual void f(); int x; };
struct alignas(16) Overaligned { int x; };
struct MemberPointer { int Parent::*p; };
struct ContainsBits { HasBits x; };

// UNSUPPORTED: HasBits
// LAYOUT: record Parent 4 4
// LAYOUT: field Parent x 0
// UNSUPPORTED: Derived
// UNSUPPORTED: Dynamic
// UNSUPPORTED: Overaligned
// UNSUPPORTED: MemberPointer
// UNSUPPORTED: ContainsBits
