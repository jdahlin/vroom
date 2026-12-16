/* [expr.const]/13: a constexpr constructor that takes a reference to a
   dynamically initialized static object of a derived class and keeps its
   address as a base (libstdc++'s reference_wrapper<const Base>, OpenTTD's
   chunk handler tables): the address names the static object, not the
   parameter. */
struct H { int x; };
struct D : H { D() : H{3} {} };
static const D d;
template <class T> constexpr T *addr(T &r) noexcept { return __builtin_addressof(r); }
template <class T> struct R {
    T *p;
    static constexpr T *fun(T &r) noexcept { return addr(r); }
    static void fun(T &&) = delete;
    template <class U> constexpr R(U &&u) : p(R::fun(static_cast<U &&>(u))) {}
    T &get() const { return *p; }
};
static const R<const H> a(d);
int main() { return a.get().x == 3 ? 0 : 1; }
