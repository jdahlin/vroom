/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.prim.lambda.capture]/11: decltype((x)) in the trailing return type of
// a lambda that captures x by copy is that of the closure's member, const
// unless the lambda is mutable.
template<class A,class B>constexpr bool same=false; template<class A>constexpr bool same<A,A> =true;
int main(){int x=3;int&r=x;const int k=1;
 auto a=[x]()->decltype((x)){return x;}; static_assert(same<decltype(a()),const int&>);
 auto b=[x]()mutable->decltype((x)){return x;}; static_assert(same<decltype(b()),int&>);
 auto c=[&x]()->decltype((x)){return x;}; static_assert(same<decltype(c()),int&>);
 auto d=[=]()->decltype((x)){return x;}; static_assert(same<decltype(d()),const int&>);
 auto e=[y=x]()->decltype((y)){return y;}; static_assert(same<decltype(e()),const int&>);
 auto f=[y=x]()mutable->decltype((y)){return y;}; static_assert(same<decltype(f()),int&>);
 auto g=[r]()->decltype((r)){return r;}; static_assert(same<decltype(g()),const int&>);
 auto h=[x](auto z)->decltype((x)){return x;}; static_assert(same<decltype(h(1)),const int&>);
 auto i=[x]()->decltype(x){return x;}; static_assert(same<decltype(i()),int>);
 auto j=[y=x](auto z)->decltype((y)){return y;}; static_assert(same<decltype(j(1)),const int&>);
 auto l=[&]()->decltype((x)){return x;}; static_assert(same<decltype(l()),int&>);
 auto m=[=]{return [x]()->decltype((x)){return x;}();}; 
 auto n=[x]()mutable{return [x]()->decltype((x)){return x;}();}; 
 auto o=[x](auto z)->decltype(z+x){return x;}; static_assert(same<decltype(o(1l)),long>);
 return a()+b()+c()+d()+e()+f()+g()+h(1)+i()+j(1)+l()+m()+n()+o(2)-42;}
