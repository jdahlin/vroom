/* cxx-run-flags: -std=c++17 */
/* [temp.class.order], [temp.deduct.type]/5.1: a typename-specifier argument
   (enable_if_t<C<From>::value>) is a non-deduced context in partial
   ordering: a specialization for one From is more specialized (llvm's
   CastInfo with ScalarEvolution's CastInfo<SCEVUseT<P>, const SCEVUse>) */
template <bool, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class T> struct is_simple { static constexpr bool value = false; };
template <class P> struct use {};
template <class To, class From, class E = void> struct info { static constexpr int v = 0; };
template <class To, class From> struct info<To, From, enable_if_t<!is_simple<From>::value>> { static constexpr int v = 1; };
template <class P> struct info<use<P>, const use<int>, enable_if_t<!is_simple<const use<int>>::value>> { static constexpr int v = 2; };


int main() { return info<use<char>, const use<int>>::v == 2 && info<int, int>::v == 1 ? 0 : 1; }
