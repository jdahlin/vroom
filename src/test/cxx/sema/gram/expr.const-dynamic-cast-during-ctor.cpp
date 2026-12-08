// [class.cdtor]/5, [expr.const]/5.14: dynamic_cast during construction
// uses the object currently under construction as the dynamic type.
struct A { virtual void a(); };
struct B : A {};
struct C2 { virtual void c2(); };
struct C : A, C2 {
  A *c = dynamic_cast<A *>(static_cast<C2 *>(this));
};
struct D { virtual void d(); };
struct F : B, C, D {
  void *f = dynamic_cast<void *>(static_cast<D *>(this));
};
struct Padding { virtual void padding(); };
struct G : Padding, F {};

constexpr bool check() {
  G g;
  return g.c == static_cast<A *>(static_cast<C *>(&g)) &&
         dynamic_cast<A *>(static_cast<C2 *>(&g)) == nullptr &&
         g.f == static_cast<void *>(static_cast<F *>(&g)) &&
         dynamic_cast<void *>(static_cast<D *>(&g)) == &g;
}
static_assert(check());
