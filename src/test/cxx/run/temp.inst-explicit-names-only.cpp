/* [temp.inst]/2: an explicit instantiation of a class does not define the
   specializations its member declarations only name. */
namespace std { template <class T> struct Alloc { static_assert(!__is_const(T), "no const"); }; }
template <class T, unsigned N, class A = std::Alloc<T>> struct SV { T *p; };
template <unsigned B> struct FT {
  using float_t = float;
  template <unsigned N> static int Set(const SV<const float_t, N> &e) { return N; }
  template <unsigned N> static int Set(const SV<float_t, N> &e, int) { return N + 100; }
  static int Set(int) { return 1; }
  static int g() { SV<float_t, 3> v{}; return Set(v, 0) + Set(2); }
};
template struct FT<32>;
int main() { return FT<32>::g() != 104; }
