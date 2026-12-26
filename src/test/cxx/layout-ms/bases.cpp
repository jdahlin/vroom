/* Non-virtual single and multiple inheritance of non-empty bases, and a
   single empty base.  The base takes its whole size, tail padding included
   (clang's -fdump-record-layouts for x86_64-pc-windows-msvc, cl 19.52). */
struct A { int a; char c; };
struct B : A { char d; };
struct E {};
struct C : E { int x; };
struct N : E {};
struct F : A { E e; };
struct I { char c; };
struct J : I { int x; };
struct K : I { char y; };
struct L : K { char z; };
struct Q : A, I { char w; };
static_assert(sizeof(A) == 8 && alignof(A) == 4);
static_assert(__builtin_offsetof(A, a) == 0);
static_assert(__builtin_offsetof(A, c) == 4);
static_assert(sizeof(B) == 12 && alignof(B) == 4);
static_assert(__builtin_offsetof(B, d) == 8);
static_assert(sizeof(E) == 1 && alignof(E) == 1);
static_assert(sizeof(C) == 4 && alignof(C) == 4);
static_assert(__builtin_offsetof(C, x) == 0);
static_assert(sizeof(N) == 1 && alignof(N) == 1);
static_assert(sizeof(F) == 12 && alignof(F) == 4);
static_assert(__builtin_offsetof(F, e) == 8);
static_assert(sizeof(I) == 1 && alignof(I) == 1);
static_assert(__builtin_offsetof(I, c) == 0);
static_assert(sizeof(J) == 8 && alignof(J) == 4);
static_assert(__builtin_offsetof(J, x) == 4);
static_assert(sizeof(K) == 2 && alignof(K) == 1);
static_assert(__builtin_offsetof(K, y) == 1);
static_assert(sizeof(L) == 3 && alignof(L) == 1);
static_assert(__builtin_offsetof(L, z) == 2);
static_assert(sizeof(Q) == 12 && alignof(Q) == 4);
static_assert(__builtin_offsetof(Q, w) == 9);

/* Several empty bases, an empty base beside a vptr, and polymorphic bases
   (clang's -fdump-record-layouts for x86_64-pc-windows-msvc). */
struct E2 {};
struct EF : E, E2 { int x; };
struct G1 { int a; };
struct EV : E { virtual void f(); };
struct EEV : E, E2 { virtual void f(); };
struct PV : G1 { virtual void f(); };
static_assert(sizeof(E2) == 1 && alignof(E2) == 1);
static_assert(sizeof(EF) == 8 && alignof(EF) == 4);
static_assert(__builtin_offsetof(EF, x) == 4);
static_assert(sizeof(G1) == 4 && alignof(G1) == 4);
static_assert(__builtin_offsetof(G1, a) == 0);
static_assert(sizeof(EV) == 8 && alignof(EV) == 8);
static_assert(sizeof(EEV) == 16 && alignof(EEV) == 8);
static_assert(sizeof(PV) == 16 && alignof(PV) == 8);
