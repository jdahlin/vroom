/* [impl.clang], [abi:expressions]: an enable_if condition is as written: tl of T{...}, cv of T(...), ix of a
   subscript. */
using size = unsigned long;
template<class C, size N> int f1(const C (&s)[N]) __attribute__((enable_if(s[N - 1u] == C{0}, ""))) { return 1; }
template<class C, size N> int f2(const C (&s)[N]) __attribute__((enable_if(s[N - 1u] == C(0), ""))) { return 1; }
template<class C, size N> int f3(const C (&s)[N]) __attribute__((enable_if(s[0] == 0, ""))) { return 1; }
template<class C> int f5(C c) __attribute__((enable_if(c == C{97}, ""))) { return 1; }
template<class C> int f6(C c) __attribute__((enable_if(c == C(), ""))) { return 1; }
template<class C> int f7(C c) __attribute__((enable_if(c != C{}, ""))) { return 1; }
int g(char c) __attribute__((enable_if(c == char{97}, ""))) { return 1; }
int use() { return f1("a") + f1(L"a") + f2("a") + f3("") + f5('a') + f6('\0') + f7('a') + g('a'); }
// MANGLE: _Z1gUa9enable_ifIXeqfL0p_tlcLi97EEEEc
// MANGLE: _Z2f1IcLm2EEUa9enable_ifIXeqixfL0p_miLm2ELj1EtlcLi0EEEEiRAT0__KT_
// MANGLE: _Z2f1IwLm2EEUa9enable_ifIXeqixfL0p_miLm2ELj1EtlwLi0EEEEiRAT0__KT_
// MANGLE: _Z2f2IcLm2EEUa9enable_ifIXeqixfL0p_miLm2ELj1EcvcLi0EEEiRAT0__KT_
// MANGLE: _Z2f3IcLm1EEUa9enable_ifIXeqixfL0p_Li0ELi0EEEiRAT0__KT_
// MANGLE: _Z2f5IcEUa9enable_ifIXeqfL0p_tlcLi97EEEEiT_
// MANGLE: _Z2f6IcEUa9enable_ifIXeqfL0p_cvc_EEEiT_
// MANGLE: _Z2f7IcEUa9enable_ifIXnefL0p_tlcEEEiT_
