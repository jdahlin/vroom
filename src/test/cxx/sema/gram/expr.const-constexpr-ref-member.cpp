// [expr.const]/13: constexpr reference initialized from a reference member
// of a constexpr reference to a lifetime-extended temporary.
struct C {
    int &&r;
};
constexpr const C &c2 = {2};
constexpr int &c2r = c2.r;
static_assert(c2r == 2);

struct NonLit {
    NonLit() {}
    int value = 0;
};
[[clang::require_constant_initialization]] const int &nl_subobj_ref =
    NonLit().value; // expected-error {{constant initializer}}
