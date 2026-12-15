// [abi:expressions] a type requirement naming an alias template through a namespace (typename d::syn_t<A, B>;) in a fold of requires-expressions (libstdc++ tuple operator<=>)
namespace d {
template <class A, class B> using syn_t = decltype(A() + B());
}
template <class...> struct tup {};
template <class... A, class... B>
    requires (sizeof...(A) == sizeof...(B)) && (requires { typename d::syn_t<A, B>; } && ...)
int g(const tup<A...> &, const tup<B...> &) { return 0; }
int main() { return g(tup<int, long>{}, tup<int, long>{}); }

// MANGLE: _Z1gIJilEJilEQaaeqsZT_sZT0_fraarqTDTplcvT__EcvT0__EEEEiRK3tupIJDpS0_EERKS3_IJDpS1_EE
