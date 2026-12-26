/* [msvc.layout.base] an empty base or member of a type that is already there: a byte more between a
   subobject that ends with a zero-sized object and one that leads with one (clang's
   layoutNonVirtualBase); sizes measured on cl.exe 19.52 and checked against clang. */
struct E {};
struct F : E {};
struct N { int n; };
struct A : E { E e; int x; };
struct B : E, F { int y; };
struct C { E e; F f; };
struct M2 : F, E { int y; };
struct M4 : E, N, F { int k; };
struct M5 : N, F, E { int k; };
struct s_tag {};
struct m_tag : s_tag {};
struct a_s : s_tag {};
struct a_m : a_s, m_tag {};
struct h_tag : m_tag {};
struct a_h : a_m, h_tag {};

static_assert(sizeof(E) == 1 && alignof(E) == 1);
static_assert(sizeof(F) == 1 && alignof(F) == 1);
static_assert(sizeof(N) == 4 && alignof(N) == 4);
static_assert(__builtin_offsetof(N, n) == 0);
static_assert(sizeof(A) == 8 && alignof(A) == 4);
static_assert(__builtin_offsetof(A, e) == 0);
static_assert(__builtin_offsetof(A, x) == 4);
static_assert(sizeof(B) == 8 && alignof(B) == 4);
static_assert(__builtin_offsetof(B, y) == 4);
static_assert(sizeof(C) == 2 && alignof(C) == 1);
static_assert(__builtin_offsetof(C, e) == 0);
static_assert(__builtin_offsetof(C, f) == 1);
static_assert(sizeof(M2) == 8 && alignof(M2) == 4);
static_assert(__builtin_offsetof(M2, y) == 4);
static_assert(sizeof(M4) == 8 && alignof(M4) == 4);
static_assert(__builtin_offsetof(M4, k) == 4);
static_assert(sizeof(M5) == 12 && alignof(M5) == 4);
static_assert(__builtin_offsetof(M5, k) == 8);
static_assert(sizeof(s_tag) == 1 && alignof(s_tag) == 1);
static_assert(sizeof(m_tag) == 1 && alignof(m_tag) == 1);
static_assert(sizeof(a_s) == 1 && alignof(a_s) == 1);
static_assert(sizeof(a_m) == 1 && alignof(a_m) == 1);
static_assert(sizeof(h_tag) == 1 && alignof(h_tag) == 1);
static_assert(sizeof(a_h) == 2 && alignof(a_h) == 1);
