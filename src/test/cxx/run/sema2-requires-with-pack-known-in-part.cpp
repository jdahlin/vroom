/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.variadic], [expr.prim.req]/4: an alias's requires-expression named with
   a pack known in part, int and X...: its parameter pack x becomes two
   parameters of one name, an int and a pack still */
template<bool>struct C{static constexpr int v=0;};template<>struct C<true>{static constexpr int v=1;};
template<class F,class...X>using V=C<requires(F f,X...x){f(x...);}>;
struct Fn{int operator()(int);int operator()(int,long);};
template<class F,class...X>struct W{static constexpr int v=V<F,int,X...>::v;};
static_assert(W<Fn,long>::v);static_assert(W<Fn>::v);static_assert(!W<int,long>::v);static_assert(!W<Fn,long,long>::v);
template<class F,class...X>struct W2{static constexpr int v=V<F,X...>::v;};
static_assert(W2<Fn,int,long>::v);static_assert(!W2<Fn>::v);
template<class F,class...X>struct W3{static constexpr int v=V<F,X...,long>::v;};
static_assert(W3<Fn,int>::v);
int main(){}
