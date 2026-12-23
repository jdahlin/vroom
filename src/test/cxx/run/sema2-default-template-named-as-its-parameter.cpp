/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.scope.pdecl]/12: a template template parameter is not yet declared
   in its own default argument: `class And = And` names the template
   outside */
template <class...> struct all { static constexpr bool value = true; };
template <class... T> using And = all<T...>;
template <bool B, class X = int> struct En {}; template <class X> struct En<true, X> { using type = X; };
namespace n {
template <class... T> struct Tup {
  int v = 0;
  template <template <class...> class And = And, typename En<And<T...>::value>::type = 0> Tup(const T &...) : v(1) {}
};
}
n::Tup<int> f() { return {1}; }
static n::Tup<int> g() { return {2}; }
int main() { return f().v + g().v - 2; }
