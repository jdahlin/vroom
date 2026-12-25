/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:clang_builtin_functions]: a class with a union member of defaulted copies is trivially copyable
template<class T> union P { T v; char e; constexpr P() : e() {} constexpr ~P() requires __is_trivially_destructible(T) = default; constexpr ~P() {} constexpr P(const P&) = default; P& operator=(const P&)=default; };
template<class T> struct Opt { P<T> p; bool b = false; Opt() = default; Opt(T t) : p(), b(true) { p.v = t; } };
template<class T> struct At { T t; static void clr(T* p) { __builtin_clear_padding(p); } At() { clr(&t); } };
At<Opt<float>> a;
int main() { static_assert(__is_trivially_copyable(Opt<float>)); return a.t.b; }
