// [abi:expressions] a new-expression and a cast in a function template's requires-clause and noexcept-specifier
// (libstdc++'s std::construct_at)
// MANGLE: _Z2mkI1SJiEQrqXgsnwcvPvLi0E_T_pispcl7declvalIT0_EEEEEPS2_S4_DpOS3_
using size_t = decltype(sizeof 0);
inline void *operator new(size_t, void *p) noexcept { return p; }
template <class T> T&& declval() noexcept;
template <typename T, typename... A> requires requires { ::new((void*)0) T(declval<A>()...); }
constexpr T* mk(T* p, A&&... a) noexcept(noexcept(::new((void*)0) T(declval<A>()...))) { return p; }
struct S { S(int); };
S* g(S* p) { return mk(p, 3); }
