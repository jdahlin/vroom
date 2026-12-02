/* [expr.const], [class.inhctor.init]: an inherited constructor of a member
   class of a class template, defined only when odr-used, called first in a
   constant expression (llvm-libc's FPStorage<T>::Exponent in V8), and at
   run time */
template <int K> struct St {
  template <class T> struct TI {
    constexpr explicit TI(T v) : v(v) {}
    constexpr TI(const TI &) = default;
    constexpr TI &operator=(const TI &) = default;
    constexpr explicit operator T() const { return v; }
  protected:
    T v;
  };
  struct E : TI<int> {
    using UP = TI<int>;
    using UP::UP;
    static constexpr auto z() { return E(K); }
  };
  static constexpr int enc(E e) { return static_cast<int>(e); }
};
constexpr int a = St<3>::enc(St<3>::E::z());
static_assert(a == 3);
int run(int k) { return St<5>::enc(St<5>::E(k)); }
int main() { return a - 3 + run(4) - 4; }
