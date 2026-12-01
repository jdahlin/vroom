/* [abi:expressions] a constant named in a dependent expression of the signature:
   L_Z <encoding> E (V8's ShuffleEntry<simd_size> with its enable_if default) */
constexpr int k1 = 16, k2 = 32;
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <int n, typename = enable_if_t<n == k1 || n == k2>>
struct SE;
template <> struct SE<16> { int a[16]; };
struct S {
  template <int n>
  static bool f(const SE<n> **c) requires(n == k1 || n == k2) { return c; }
};
bool g(const SE<16> **c) { return S::f<16>(c); }
// MANGLE: _ZN1S1fILi16EEEbPPK2SEIXT_EN9enable_ifIXooeqT_L_ZL2k1EeqT_L_ZL2k2EEvE4typeEEQooeqT_L_ZL2k1EeqT_L_ZL2k2E
