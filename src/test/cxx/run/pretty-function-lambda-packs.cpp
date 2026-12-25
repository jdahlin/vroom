/* cxx-run-flags: -std=c++20 -fno-sema2 */
// [impl.clang] __PRETTY_FUNCTION__ of lambdas with packs of their own, with
// no, one and several elements, in functions and in templates: the pack as
// written, "T..." and "auto...".
extern "C" int puts(const char *);
template<class U> void in(U u){ auto a=[]<class...T>(T...){puts(__PRETTY_FUNCTION__);}; a(1,2); a(); auto b=[](U, auto...){puts(__PRETTY_FUNCTION__);}; b(u); b(u,1,2); auto c=[](U){puts(__PRETTY_FUNCTION__);}; c(u);}
template<class...P> void pk(P...p){ auto a=[](auto...){puts(__PRETTY_FUNCTION__);}; a(); a(p...); auto b=[]<class...T>(int, T&&...){puts(__PRETTY_FUNCTION__);}; b(1); b(1,2L,'c'); }
int main(){
 auto a=[]<class...T>(T...){puts(__PRETTY_FUNCTION__);}; a(1,2); a(); a(1);
 auto b=[]<class...T>(T&&...){puts(__PRETTY_FUNCTION__);}; b(1,2); b();
 auto c=[]<class...T>(int,T...){puts(__PRETTY_FUNCTION__);}; c(1); c(1,2); c(1,2,3);
 auto d=[]<class...T>(T&...){puts(__PRETTY_FUNCTION__);}; int i=0; long l=0; d(i); d(i,l); d();
 auto e=[](auto...x){puts(__PRETTY_FUNCTION__);}; e(); e(1); e(1,2L);
 auto f=[](auto&&...x){puts(__PRETTY_FUNCTION__);}; f(); f(i,2);
 auto g=[](int, auto x, auto...y){puts(__PRETTY_FUNCTION__);}; g(1,2); g(1,2,3);
 auto h=[]<class A,class...T>(A,T...)->A{puts(__PRETTY_FUNCTION__);return A();}; h(1); h(1,2);
 auto j=[]<int...N>(){puts(__PRETTY_FUNCTION__);}; j.operator()<1,2>();
 auto k=[](auto x){return [](auto...y){puts(__PRETTY_FUNCTION__);};}; k(1)(); k(1)(2,'c');
 in(3); in('c'); pk(); pk(1,2.0);
}
