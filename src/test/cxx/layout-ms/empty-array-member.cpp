/* An array of empty classes is an empty subobject that ends its class, so
   clang moves D's next base apart (x at 3, size 4). */
struct E {};
struct B { char b; };
struct A : B { E e[1]; };
struct D : A, E { char x; };
static_assert(sizeof(E) == 1 && alignof(E) == 1);
static_assert(sizeof(B) == 1 && alignof(B) == 1);
static_assert(__builtin_offsetof(B, b) == 0);
static_assert(sizeof(A) == 2 && alignof(A) == 1);
static_assert(__builtin_offsetof(A, e) == 1);
static_assert(sizeof(D) == 4 && alignof(D) == 1);
static_assert(__builtin_offsetof(D, x) == 3);
/* so does a class of zero-length arrays alone */
struct Z { char a[0]; };
struct F { E e; Z z; char c; };
struct G : F, E { char x; };
static_assert(sizeof(Z) == 1 && alignof(Z) == 1);
static_assert(__builtin_offsetof(Z, a) == 0);
static_assert(sizeof(F) == 3 && alignof(F) == 1);
static_assert(__builtin_offsetof(F, e) == 0);
static_assert(__builtin_offsetof(F, z) == 1);
static_assert(__builtin_offsetof(F, c) == 2);
static_assert(sizeof(G) == 5 && alignof(G) == 1);
static_assert(__builtin_offsetof(G, x) == 4);
