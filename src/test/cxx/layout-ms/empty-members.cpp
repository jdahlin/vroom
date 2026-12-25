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

static_assert(sizeof(E) == 1 && alignof(E) == 1);
static_assert(sizeof(F) == 1 && alignof(F) == 1);
static_assert(sizeof(N) == 4 && alignof(N) == 4);
static_assert(__builtin_offsetof(N, n) == 0);
static_assert(sizeof(G1) == 8 && alignof(G1) == 4);
static_assert(__builtin_offsetof(G1, e) == 0);
static_assert(__builtin_offsetof(G1, z) == 4);
static_assert(sizeof(G2) == 8 && alignof(G2) == 4);
static_assert(__builtin_offsetof(G2, e) == 0);
static_assert(__builtin_offsetof(G2, z) == 4);
static_assert(sizeof(G3) == 8 && alignof(G3) == 4);
static_assert(__builtin_offsetof(G3, z) == 0);
static_assert(__builtin_offsetof(G3, e) == 4);
static_assert(sizeof(G4) == 8 && alignof(G4) == 4);
static_assert(__builtin_offsetof(G4, n) == 0);
static_assert(__builtin_offsetof(G4, e) == 4);
static_assert(sizeof(H1) == 8 && alignof(H1) == 4);
static_assert(__builtin_offsetof(H1, f) == 0);
static_assert(__builtin_offsetof(H1, z) == 4);
static_assert(sizeof(H2) == 8 && alignof(H2) == 4);
static_assert(__builtin_offsetof(H2, a) == 0);
static_assert(__builtin_offsetof(H2, b) == 1);
static_assert(__builtin_offsetof(H2, z) == 4);
static_assert(sizeof(EM2) == 2 && alignof(EM2) == 1);
static_assert(__builtin_offsetof(EM2, e) == 0);
static_assert(__builtin_offsetof(EM2, f) == 1);
