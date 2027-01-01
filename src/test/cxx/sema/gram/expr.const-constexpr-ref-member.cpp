// [expr.const]/13: constexpr reference initialized from a reference member
// of a constexpr reference to a lifetime-extended temporary.
struct C {
    int &&r;
};
constexpr const C &c2 = {2};
constexpr int &c2r = c2.r;
static_assert(c2r == 2); /*% error */

struct NonLit {
    NonLit() {}
    int value = 0;
};
[[clang::require_constant_initialization]] const int &nl_subobj_ref = /*% error */
    NonLit().value; // expected-error {{constant initializer}} /*% differs why=the test is newer than clang 23: clang 23 has no error here either */

// A subobject of an automatic object is not a permitted result.
struct M {
    int i;
};
constexpr M gm{2};
constexpr const int &gm_ref = gm.*(&M::i);
static_assert(gm_ref == 2);
void automatic_member() {
    constexpr M obj{1};
    constexpr const int &bad = obj.*(&M::i); // expected-error {{constant expression}}
}
