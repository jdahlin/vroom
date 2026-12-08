// [expr.dynamic.cast]/9: a cross-cast to an empty public base succeeds, so a
// claim that it is null is never accepted.
struct E {};
struct B {
  virtual void f() {}
};
struct D : B, E {};
constexpr D d;
static_assert(dynamic_cast<const E *>(static_cast<const B *>(&d)) == nullptr); // expected-error {{}}
