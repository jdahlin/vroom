/* [msvc.layout.base] the bases with a vfptr are laid out first, in declaration order, then the
   others, then the members; numbers measured on cl.exe 19.52 and checked against clang. */
struct Emp {};
struct NP { int a; };
struct P { int b; virtual void f() {} };
struct P2 { int c; virtual void g() {} };
struct D1 : NP, P { int x; };
struct D3 : Emp, P { int x; };
struct D5 : NP, P { int x; virtual void f() {} };
struct D6 : NP, P, P2 { int x; };
struct D8 : Emp, NP, P { int x; };

static_assert(sizeof(Emp) == 1 && alignof(Emp) == 1);
static_assert(sizeof(NP) == 4 && alignof(NP) == 4);
static_assert(__builtin_offsetof(NP, a) == 0);
static_assert(sizeof(P) == 16 && alignof(P) == 8);
static_assert(__builtin_offsetof(P, b) == 8);
static_assert(sizeof(P2) == 16 && alignof(P2) == 8);
static_assert(__builtin_offsetof(P2, c) == 8);
static_assert(sizeof(D1) == 24 && alignof(D1) == 8);
static_assert(__builtin_offsetof(D1, x) == 20);
static_assert(sizeof(D3) == 24 && alignof(D3) == 8);
static_assert(__builtin_offsetof(D3, x) == 16);
static_assert(sizeof(D5) == 24 && alignof(D5) == 8);
static_assert(__builtin_offsetof(D5, x) == 20);
static_assert(sizeof(D6) == 40 && alignof(D6) == 8);
static_assert(__builtin_offsetof(D6, x) == 36);
static_assert(sizeof(D8) == 24 && alignof(D8) == 8);
static_assert(__builtin_offsetof(D8, x) == 20);
