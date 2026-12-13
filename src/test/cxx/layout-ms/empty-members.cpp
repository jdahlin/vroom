/* [msvc.layout.empty] an empty member beside an empty base or another empty
   member is placed as any member; sizes and offsets are cl.exe's (measured). */
struct E {};
struct F : E {};
struct N { int n; };
struct G1 : F { E e; int z; };
struct G2 : E { E e; int z; };
struct G3 : E { int z; E e; };
struct G4 : E { N n; E e; };
struct H1 : E { F f; int z; };
struct H2 { E a; E b; int z; };
struct EM2 : E { E e; E f; };

// LAYOUT: record E 1 1
// LAYOUT: record F 1 1
// LAYOUT: record N 4 4
// LAYOUT: field N n 0
// LAYOUT: record G1 8 4
// LAYOUT: field G1 e 0
// LAYOUT: field G1 z 4
// LAYOUT: record G2 8 4
// LAYOUT: field G2 e 0
// LAYOUT: field G2 z 4
// LAYOUT: record G3 8 4
// LAYOUT: field G3 z 0
// LAYOUT: field G3 e 4
// LAYOUT: record G4 8 4
// LAYOUT: field G4 n 0
// LAYOUT: field G4 e 4
// LAYOUT: record H1 8 4
// LAYOUT: field H1 f 0
// LAYOUT: field H1 z 4
// LAYOUT: record H2 8 4
// LAYOUT: field H2 a 0
// LAYOUT: field H2 b 1
// LAYOUT: field H2 z 4
// LAYOUT: record EM2 2 1
// LAYOUT: field EM2 e 0
// LAYOUT: field EM2 f 1
