// [class.copy.assign]/2: the implicit copy assignment operator is
// W& operator=(W&) when a subobject's takes M&.
struct M {
    int n;
    M &operator=(M &) = default;
};
struct W {
    M m;
};
struct D : M {};
struct A {
    W w[2];
};

static_assert(__is_assignable(W &, W &));
static_assert(!__is_assignable(W &, const W &));
static_assert(!__is_assignable(W &, W));
static_assert(__is_assignable(D &, D &));
static_assert(!__is_assignable(D &, const D &));
static_assert(__is_assignable(A &, A &));
static_assert(!__is_assignable(A &, const A &));

// A move assignment operator of the subobject still moves the owner.
struct Mv {
    int n;
    Mv &operator=(Mv &) = default;
    Mv &operator=(Mv &&) = default;
};
struct V {
    Mv m;
};
static_assert(__is_assignable(V &, V));
static_assert(!__is_assignable(V &, const V &));

// The X& operator assigns each subobject from a non-const lvalue, which
// chooses a user-provided operator=(U&).
struct U {
    U &operator=(const U &) = default;
    U &operator=(U &);
    U &operator=(U &&) = default;
};
struct Both : M, U {};
static_assert(!__is_trivially_assignable(Both &, Both &));

void f(W &a, W &b, V &v) {
    a = b;
    v = V();
}
