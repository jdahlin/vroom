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

// A derived lvalue binds the X& parameter ([dcl.init.ref]/5).
struct Dw : W {};
void g(W &target, Dw &source, const Dw &c) {
    target = source;
}
static_assert(__is_assignable(W &, Dw &));
static_assert(!__is_assignable(W &, const Dw &));
static_assert(!__is_assignable(W &, Dw));

// A subobject whose own copy takes const U& passes it a const source.
struct U2 {
    U2 &operator=(const U2 &) = default;
    U2 &operator=(U2 &);
    U2 &operator=(U2 &&) = default;
};
struct V2 {
    U2 u;
};
struct W2 {
    M m;
    V2 v;
};
static_assert(__is_trivially_assignable(W2 &, W2 &));
