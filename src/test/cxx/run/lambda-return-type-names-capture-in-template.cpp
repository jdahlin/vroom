/* cxx-run-flags: -std=c++20 -fsema2 */
// The same in a function template, the closure instantiated.
template<class A,class B>constexpr bool same=false; template<class A>constexpr bool same<A,A> =true;
template<class T>int t(T x){
 auto a=[x]()->decltype((x)){return x;}; static_assert(same<decltype(a()),const T&>);
 auto h=[x](auto z)->decltype((x)){return x;}; static_assert(same<decltype(h(1)),const T&>);
 auto k=[x]{ static_assert(same<decltype((x)),const T&>); return 1;}; 
 auto m=[=]()mutable->decltype((x)){return x;}; static_assert(same<decltype(m()),T&>);
 auto e=[y=x]()->decltype((y)){return y;}; static_assert(same<decltype(e()),const T&>);
 auto g=[x](auto z){ static_assert(same<decltype((x)),const T&>); return 1;}; 
 return a()+h(1)+k()+m()+e()+g(1)-14;}
int main(){return t(3)+t(3L);}
