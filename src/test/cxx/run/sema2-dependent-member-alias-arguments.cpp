/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.type]/9: the arguments of a template-id passed to a member alias
// template of a dependent specialization are converted to the template they name
// (the standard library's __select_int, a base of __conditional_t)
template <class T, T v> struct IC { static constexpr T value = v; using type = IC; };
template <bool B> struct Cond { template <class A, class C> using type = A; };
template <> struct Cond<false> { template <class A, class C> using type = C; };
template <bool B, class A, class C> using cond_t = typename Cond<B>::template type<A, C>;
template <class T> struct Traits { static constexpr T max = static_cast<T>(~T(0)); };
template <unsigned long long V, class... I> struct Sel;
template <unsigned long long V, class I, class... Is>
struct Sel<V, I, Is...> : cond_t<(V <= Traits<I>::max), IC<I, (I)V>, Sel<V, Is...>> {};
template <unsigned long long V> struct Sel<V> {};
int main() { return Sel<300, unsigned char, unsigned short, unsigned>::value == 300 ? 0 : 1; }
