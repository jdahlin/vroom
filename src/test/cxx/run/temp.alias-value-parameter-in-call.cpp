/* [temp.over.link], [abi:expressions]: an alias template given another non-type
   parameter, used in a dependent call: its <template-param> (libstdc++'s
   std::tuple before C++20, _TCC<_Cond>) */
template<bool B, class T=void> struct en{}; template<class T> struct en<true,T>{typedef T type;};
template<bool C, class T=void> using ent = typename en<C,T>::type;
template<bool, class... E> struct TC { template<class... A> static constexpr bool is(){ return true; } };
template<class... E> struct tup {
  template<bool Cond> using TCC = TC<Cond, E...>;
  template<bool Cond, class... A> using IC = ent<TCC<Cond>::template is<A...>(), bool>;
  template<bool NE = (sizeof...(E) >= 1), IC<NE, const E&...> = true> tup(const E&...) {}
  template<class... U, bool V = (sizeof...(U)>=1), IC<V, U...> = true> tup(U&&...) {}
};
int main(){ int a=0; const int b=1; tup<int> t(b); tup<int> u(2.0); }
