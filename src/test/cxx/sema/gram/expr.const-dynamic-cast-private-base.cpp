// [expr.dynamic.cast]/9, [expr.const]/5.14: dynamic_cast from a non-public
// base class to a derived class fails (null pointer, or not a constant
// expression for a reference cast).
struct B { virtual void b(); };
struct E { virtual void e(); };
struct F : B, private E {};
struct G : F {};

constexpr G g;
static_assert(dynamic_cast<const F *>((const E *)&g) == nullptr);
constexpr int bad = (dynamic_cast<const F &>((const E &)g), 0); /*% error */
