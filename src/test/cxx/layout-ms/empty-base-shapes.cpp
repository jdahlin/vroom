/* An empty base beside a bit-field, an alignment attribute and #pragma pack
   on a class with a vfptr (clang's sizeof and alignof for
   x86_64-pc-windows-msvc, checked by clang's -fsyntax-only). */
struct E {};
struct Bf : E { unsigned x : 3; };
struct Al : E { alignas(16) int x; };
#pragma pack(push, 1)
struct Pk : E { virtual void f(); char c; };
#pragma pack(pop)
// LAYOUT: record E 1 1
// LAYOUT: record Bf 4 4
// LAYOUT: field Bf x 0
// LAYOUT: record Al 16 16
// LAYOUT: field Al x 0
// LAYOUT: record Pk 9 1
// LAYOUT: field Pk c 8
