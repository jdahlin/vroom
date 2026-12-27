/* [temp.over.link]/6: a function template declared, used, then defined with an unnamed template-parameter of an alias (q20::to_address) */
namespace s { template <bool B, class T = void> struct EI {}; template <class T> struct EI<true, T> { using type = T; }; template <bool B, class T = void> using et = typename EI<B, T>::type;
template <class T> inline constexpr bool isp = false; template <class T> inline constexpr bool isp<T *> = true; }
struct It { int *p; int *operator->() const noexcept { return p; } };
template <typename T> constexpr T *ta(T *p) noexcept { return p; }
template <typename P, s::et<!s::isp<P>, bool> = true> constexpr auto ta(const P &p) noexcept;
template <class P> struct h { static constexpr auto get(const P &p) noexcept { return ta(p.operator->()); } };
template <typename P, s::et<!s::isp<P>, bool>> constexpr auto ta(const P &p) noexcept { return h<P>::get(p); }
int main() { int v = 4; It i{&v}; int *b = nullptr; b = ta(i); return *b - 4; }
