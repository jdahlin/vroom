/* [impl.clang] A::name in a requires-clause with A a namespace's alias
   template (libstdc++'s span converting constructor,
   __is_array_convertible<_Type, _OType>::value): the alias is kept as written,
   sr <source-name> <template-args> E <source-name>. */
namespace std {
template <class T, class U> struct is_conv { static constexpr bool value = true; };
template <class A, class B> using is_array_conv = is_conv<A, B>;
template <class T> struct span {
    template <class O> requires (is_array_conv<T, O>::value)
    span(const span<O> &) {}
    span() {}
};
}
void f(std::span<char> a) { std::span<const char> b = a; (void)b; }
// MANGLE: _ZNSt4spanIKcEC2IcQsr13is_array_convIT_TL0__EE5valueEERKS_IS3_E
