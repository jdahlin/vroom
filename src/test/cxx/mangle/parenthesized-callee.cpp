/* [abi:expressions]: `cp <simple-id> <expression>* E`, a call whose callee's
   name is in parentheses, so that there is no argument-dependent lookup;
   `cl` where it is not a simple name; an overload set as an argument */
template <unsigned long... I> struct Seq {};
template <typename T> int impl(const T &, Seq<0>, char) { return 1; }
template <unsigned long I, typename T> auto unpack(const T &t) -> decltype((impl)(t, Seq<I>{}, 0)) { return (impl)(t, Seq<I>{}, 0); }
int f() { return unpack<0>(3); }
template <typename T> int gen(T) { return 1; }
template <typename T> auto a(T t) -> decltype((gen)(t)) { return 1; }
template <typename T> auto b(T t) -> decltype((gen<T>)(t)) { return 1; }
template <typename T> auto c(T t) -> decltype(gen(t)) { return 1; }
template <typename T> auto d(T t) -> decltype(((gen))(t)) { return 1; }
template <typename T> auto e(T t) -> decltype((::gen)(t)) { return 1; }
namespace n { template <typename T> int q(T) { return 1; } }
template <typename T> auto g(T t) -> decltype((n::q)(t)) { return 1; }
int plain(int);
template <typename T> auto h(T t) -> decltype((plain)(t)) { return 1; }
int k() { return a(1) + b(1) + c(1) + d(1) + e(1) + g(1) + h(1); }
namespace two { template <class T> int r(T) { return 1; } template <class T> int r(T, int) { return 1; } }
template <class F, class T> int with(F, T);
template <class T> int with(int (*)(T), T);
template <typename T> auto m(T t) -> decltype((two::r)(t)) { return 1; }
template <typename T> auto n1(T t) -> decltype((two::r<T>)(t)) { return 1; }
template <typename T> auto o(T t) -> decltype((&gen)(t)) { return 1; }
template <typename T> auto p(T t) -> decltype(with(gen, t)) { return 1; }
template <typename T> auto q(T t) -> decltype(with(two::r<T>, t)) { return 1; }
int k2() { return m(1) + n1(1) + o(1) + p(1) + q(1); }
// MANGLE: _Z1aIiEDTcp3genfp_EET_
// MANGLE: _Z1bIiEDTcp3genIT_Efp_EES0_
// MANGLE: _Z1cIiEDTcl3genfp_EET_
// MANGLE: _Z1dIiEDTcp3genfp_EET_
// MANGLE: _Z1eIiEDTclgs3genfp_EET_
// MANGLE: _Z1gIiEDTclsr1nE1qfp_EET_
// MANGLE: _Z1hIiEDTclL_Z5plainiEfp_EET_
// MANGLE: _Z1mIiEDTclsr3twoE1rfp_EET_
// MANGLE: _Z1oIiEDTclad3genfp_EET_
// MANGLE: _Z1pIiEDTcl4with3genfp_EET_
// MANGLE: _Z1qIiEDTcl4withsr3twoE1rIT_Efp_EES0_
// MANGLE: _Z2n1IiEDTclsr3twoE1rIT_Efp_EES0_
// MANGLE: _Z6unpackILm0EiEDTcp4implfp_tl3SeqIJXT_EEEELi0EEERKT0_
