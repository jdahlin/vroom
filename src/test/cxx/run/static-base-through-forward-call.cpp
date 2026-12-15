/* [expr.const]/13: the address of a base of a dynamically initialized static
   object, taken in a constexpr constructor from what std::forward returns (a
   call returning a reference to the object, libstdc++'s reference_wrapper
   and OpenTTD's chunk handler tables): the address names the static object,
   not the call. */
struct H { int x; H(int v) : x(v) {} virtual ~H() = default; virtual void f() const = 0; };
struct D : H { D() : H(3) {} void f() const override {} };
static const D d;
template <class T> struct NoRef { typedef T type; };
template <class T> struct NoRef<T &> { typedef T type; };
template <class T> constexpr T &&fwd(typename NoRef<T>::type &t) noexcept { return static_cast<T &&>(t); }
template <class T> constexpr T *addr(T &r) noexcept { return __builtin_addressof(r); }
template <class T> struct R {
    T *p;
    static constexpr T *fun(T &r) noexcept { return addr(r); }
    static void fun(T &&) = delete;
    template <class U> constexpr R(U &&u) : p(R::fun(fwd<U>(u))) {}
    T &get() const { return *p; }
};
static const R<const H> tab[] = { d, };
int main() { if (tab[0].get().x != 3)
        return 1;
    return 0; }
