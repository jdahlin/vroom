// [dcl.fct.def.default]/2: defaulted copy assignment operator taking non-const
// lvalue reference X&.
struct NonConst {
    int x;
    NonConst &operator=(NonConst &) = default;
};

static_assert(__is_trivially_assignable(NonConst &, NonConst &));
static_assert(!__is_trivially_assignable(NonConst &, const NonConst &));

int f(NonConst &a, NonConst &b) {
    a = b;
    return a.x;
}

struct SuppressesMove {
    NonConst m;
    SuppressesMove(SuppressesMove &) = default;
};
static_assert(!__is_assignable(SuppressesMove &, SuppressesMove &&));
