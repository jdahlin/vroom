/* cxx-run-flags: -std=c++20 -fsema2 */
// std: c++20
// [basic.link], [impl.clang]: what a constraint, a dependent template-argument
// or an array bound of a signature names gives the function template no internal
// linkage: a constant or an unnamed enumeration of this unit.
enum{kk=2}; constexpr int cc=2; enum N{nn=2};
template<int>struct I{typedef int type;}; template<bool,class>struct If{typedef int type;};
template<class T>int a(T,I<kk+sizeof(T)>*){return 0;}
template<class T>int b(T,I<cc+sizeof(T)>*){return 0;}
template<class T>I<kk+sizeof(T)>* c(T){return 0;}
template<class T>typename I<kk+sizeof(T)>::type d(T){return 0;}
template<class T>typename I<cc+sizeof(T)>::type e(T){return 0;}
template<class T>typename If<sizeof(T)==kk,int>::type f(T){return 0;}
template<class T>typename If<sizeof(T)==kk,int>::type* g(T){return 0;}
template<class T>int h(T,typename I<kk+sizeof(T)>::type){return 0;}
template<class T>auto i(T)->decltype(kk+sizeof(T)){return 0;}
template<class T>int j(T,int(*)[kk+sizeof(T)]){return 0;}
template<class T>int k(T,int(*)[cc+sizeof(T)]){return 0;}
template<class T,int N>concept AtLeast=sizeof(T)>=N; constexpr int least=2;
template<AtLeast<least> T>int cf(T t){static int n;return ++n;} template int cf(int);
enum{kk2=2}; template<class T,int N>concept Sz=sizeof(T)>=N;
int cg(Sz<kk2> auto x){static int n;return ++n;} template int cg(int);
struct M{template<AtLeast<least> T>int m(T){static int n;return ++n;} template<class T>static int o(T)requires AtLeast<T,least>{static int n;return ++n;}};
template int M::m(int); template int M::o(int);
template<int>struct CI{}; template<class T>int ch(T,CI<kk2+sizeof(T)>*){static int n;return ++n;} template int ch(int,CI<6>*);
template<AtLeast<least>...T>int v(T...){static int n;return ++n;} template int v(int,int);
template<class T>struct Q{template<AtLeast<least> U>void w(U);}; template<class T>template<AtLeast<least> U>void Q<T>::w(U){} template void Q<int>::w(int);
int main(){a(1,(I<6>*)0);b(1,(I<6>*)0);c(1);d(1);e(1);f(1);g(1);h(1,1);i(1);j(1,(int(*)[6])0);k(1,(int(*)[6])0);return cf(1)+cf(1)-3;}
