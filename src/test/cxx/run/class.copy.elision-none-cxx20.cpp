/* cxx-run-flags: -std=c++20 -fno-elide-constructors -fexceptions */
// [dcl.init]/17.6.1: a prvalue still makes the object itself since C++17; a
// returned variable is moved, as -fno-elide-constructors says.  CWG2403: a
// base or a delegating constructor's object is moved from the prvalue.
extern "C" int printf(const char*,...);
struct T{int n; T(int n):n(n){printf("T%d ",n);} T(const T&o):n(o.n){printf("copy%d ",n);} T(T&&o):n(o.n){printf("move%d ",n);} T&operator=(const T&o){n=o.n;printf("=%d ",n);return *this;} ~T(){printf("~%d ",n);} operator int()const{return n;}};
struct D:T{ D():T(T(20)){} }; struct M{ T a; T b; M():a(T(21)),b(22){} };
struct G{ T a, b; }; struct K{ operator T() const { return T(40);} };
T prv(int i){ return T(i);} T imp(int i){ return i;} T cond(bool b){ T x(1), y(2); return b? x: y;}
int by(T t){ return t.n;} T lst(){ return {9};} int ref(const T&t){return t.n;}
struct Plain{int a; Plain(int a):a(a){}}; Plain pl(){return Plain(3);}
template<class U> U tmpl(int i){ U u = U(i); return u; }
int main(){ T a = T(3); printf("|"); T b(prv(4)); printf("|"); T c = 5; printf("|"); T d = imp(6); printf("|"); T e = cond(true); printf("|");
 by(T(7)); printf("|"); by(8); printf("|"); T f = lst(); printf("|"); ref(10); ref(T(11)); printf("|"); const T &r = prv(12); printf("|"); const T &r2 = 13; printf("|");
 D dd; printf("|"); M m; printf("|"); G g = {T(30), 31}; printf("|"); T k = K(); printf("|"); T k2(K{}); T arr[2]={T(50),51}; printf("|"); T* p = new T(prv(60)); delete p; printf("|");
 T q = true ? T(70) : T(71); printf("|"); T s = tmpl<T>(80); printf("|"); a = prv(90); auto l=[]{return T(91);}; T z=l(); T zz{prv(92)}; printf("|"); try { throw T(93);} catch(T t){ printf("c "); } printf("%d\n", pl().a); return 0; }
struct Dl{ int n; Dl(int i):n(i){printf("Dl ");} Dl(Dl&&o):n(o.n){printf("Dlmove ");} Dl():Dl(Dl(3)){} ~Dl(){printf("~Dl ");} }; static Dl dl;
