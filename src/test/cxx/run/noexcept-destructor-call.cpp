/* [expr.unary.noexcept]: an explicit destructor call is potentially throwing as the destructor says */
template<class T> T& decl() noexcept;
struct A { ~A(); };
struct D { ~D() noexcept; };
struct E { ~E() noexcept(false); };
struct F { };
struct G { E e; };
static_assert(noexcept(decl<A>().~A()), "A");
static_assert(noexcept(decl<D>().~D()), "D");
static_assert(!noexcept(decl<E>().~E()), "E");
static_assert(noexcept(decl<F>().~F()), "F");
static_assert(!noexcept(decl<G>().~G()), "G");
template<class T> constexpr bool nt() { return noexcept(decl<T>().~T()); }
static_assert(nt<A>(), "tA");
static_assert(nt<F>(), "tF");
static_assert(!nt<E>(), "tE");
int main() { return 0; }
