/* An empty base beside a bit-field and an alignment attribute (clang's sizeof and alignof for
   x86_64-pc-windows-msvc, checked by clang's -fsyntax-only). */
struct E {};
struct Bf : E { unsigned x : 3; };
struct Al : E { alignas(16) int x; };
/* a member pointer to an empty class's member is no empty subobject */
struct Mp { int E::*p[1]; };
struct Mv : Mp { virtual void f(); int x; };
static_assert(sizeof(E) == 1 && alignof(E) == 1);
static_assert(sizeof(Bf) == 4 && alignof(Bf) == 4);
static_assert(sizeof(Al) == 16 && alignof(Al) == 16);
static_assert(__builtin_offsetof(Al, x) == 0);
static_assert(sizeof(Mp) == 4 && alignof(Mp) == 4);
static_assert(__builtin_offsetof(Mp, p) == 0);
static_assert(sizeof(Mv) == 16 && alignof(Mv) == 8);
static_assert(__builtin_offsetof(Mv, x) == 12);
