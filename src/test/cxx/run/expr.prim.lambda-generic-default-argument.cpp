/* cxx-run-flags: -std=c++20 -fsema2 */
// [abi:closure-types]: the operator() of a generic lambda in a member function's
// default argument is Z <function> Ed <number>, not that of one in its body.
struct J{int h(int x=[](auto a){return a;}(1)){return x+[](auto a){return a+100;}(1);}
 int i(int y=0,int x=[](auto a){return a;}(1),int z=[](int a){return a;}(2)){return x+[](auto a){return a+100;}(1);}};

struct K{int h(int x=[](auto a){struct L{int f(){static int q;return ++q;}};static int n;return ++n+L().f();}(1)){return x;}
int g(int x=[](int a){static int n;struct L{int f(){static int q;return ++q;}};return ++n+L().f();}(1)){return x;}
int i(int x=[](auto a){return [](auto b){static int n;return ++n;}(a);}(1)){return x;}
template<class T>int t(T,int x=[](auto a){static int n;return ++n;}(1)){return x;}
int fp(int(*x)(int)=[](auto a){return a;}){return x(1);}};

int main(){J j;K k;return j.h()+j.i()!=204||k.h()+k.g()+k.i()+k.t(1)+k.fp()!=7;}
