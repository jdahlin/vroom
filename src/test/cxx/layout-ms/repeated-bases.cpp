/* [msvc.layout.base] a base class that has bytes may repeat in the hierarchy: its subobjects follow each
   other (numbers measured on cl.exe 19.52, clang agrees). */
struct B { int v; };
struct L : B {};
struct R : B { int r; };
struct D : L, R {};
struct T { int t; };
struct U : T { int u; };
struct W : T { int w; };
struct X : U, W { int x; };

static_assert(sizeof(B) == 4 && alignof(B) == 4);
static_assert(__builtin_offsetof(B, v) == 0);
static_assert(sizeof(L) == 4 && alignof(L) == 4);
static_assert(sizeof(R) == 8 && alignof(R) == 4);
static_assert(__builtin_offsetof(R, r) == 4);
static_assert(sizeof(D) == 12 && alignof(D) == 4);
static_assert(sizeof(T) == 4 && alignof(T) == 4);
static_assert(__builtin_offsetof(T, t) == 0);
static_assert(sizeof(U) == 8 && alignof(U) == 4);
static_assert(__builtin_offsetof(U, u) == 4);
static_assert(sizeof(W) == 8 && alignof(W) == 4);
static_assert(__builtin_offsetof(W, w) == 4);
static_assert(sizeof(X) == 20 && alignof(X) == 4);
static_assert(__builtin_offsetof(X, x) == 16);
