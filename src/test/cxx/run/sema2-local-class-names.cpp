/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [abi:mangling-scope]: the names of the members of classes of blocks
   (.symbols has them): the function's encoding, a number for each class of
   one name, the unnamed ones' own, and the linkage of the function */
inline int f(){ struct N; N*p=0; struct N{int g(){return 1;}}; N n; return n.g()+(p!=0); }
inline int f2(){ struct N; struct N; struct N{int g(){return 1;}}; {struct N{int h(){return 1;}}; N().h();} N n; return n.g(); }
template<class T> int t(){ struct N; N*p=0; struct N{int g(){return 1;}}; N n; return n.g()+(p!=0); }
template<class T> int t2(){ struct N; struct N; struct N{int g(){return 1;}}; {struct N{int h(){return 1;}}; N().h();} N n; return n.g(); }
template<class T> int t3(){ struct N{int g(){return 1;}}; {struct N{int h(){return 1;}}; N().h();} {struct N; N*p=0;} {struct N; struct N{int k(){return 1;}}; N().k();} N n; return n.g(); }
template<class T> int t4(){ if constexpr(sizeof(T)==1){struct N{int g(){return 1;}}; N().g();} {struct N{int h(){return 1;}}; N().h();} return 1; }
inline int f5(){ {struct {int g(){return 1;}} a; a.g();} {struct N{int h(){return 1;}}; N().h();} {struct {int k(){return 1;}} a; a.k();} {enum {A}; struct {int l(){return 1;}} a; a.l();} return 1; }
template<class T> int t5(){ {struct {int g(){return 1;}} a; a.g();} {struct N{int h(){return 1;}}; N().h();} {struct {int k(){return 1;}} a; a.k();} {enum {A}; struct {int l(){return 1;}} a; a.l();} return 1; }
static int s5(){ {struct {int g(){return 1;}} a; a.g();} {struct N{int h(){return 1;}}; N().h();} {struct N{int h(){return 1;}}; N().h();} {struct {int k(){return 1;}} a; a.k();} return 1; }
inline int f6(){ {typedef struct {int g(){return 1;}} T; T().g();} {typedef struct {int g2(){return 1;}} T; T().g2();} return 1; }
extern "C" inline int f7(){ struct N{int g(){return 1;}};  return N().g(); }
extern "C" int f8(){ struct N{int g(){return 1;}};  return N().g(); }
struct C{ C(){ struct N{int g(){return 1;}}; N().g(); static int q; q++; } ~C(){ struct N{int g(){return 1;}}; N().g();} int m()const{ struct N{int g(){return 1;}}; return N().g(); } };
namespace ns{ inline int z(int){ struct N{int g(N*,N&){return 1;}}; N n; return n.g(&n,n); } }
template<class T> int id(T t){return sizeof(t);} 
inline int f9(){ struct N{int a;}; struct M{ N n; struct Q{};}; return id(N{})+id(M{})+id(M::Q{}); }
int f10(){ struct N{int a;}; return id(N{}); }
inline int f11(){ static int a; struct a{int g(){return 1;}}; {static int a; a++;} a++; return 1; }
int v;
inline int g1(){ struct B{ virtual int a(){return 1;} virtual ~B(){} }; struct D:B{ B b; int a() override {return 2;} }; D d; B&b=d; return b.a(); }
int g2(){ struct B{ virtual int a(){return 1;} virtual ~B(){} }; struct D:B{ B b; int a() override {return 2;} }; D d; B&b=d; return b.a(); }
template<class T> int g3(){ struct B{ virtual int a(){return 1;} virtual ~B(){} }; struct D:virtual B{ B b; int a() override {return 2;} }; D d; B&b=d; return b.a(); }
inline int g4(){ struct S{int x; int g(){ static int c; struct Q{int h(){static int d; return d++;}}; return c++ +Q().h(); } }; return S().g(); }
int g5(){ struct S{int x; int g(){ static int c; struct Q{int h(){static int d; return d++;}}; return c++ +Q().h(); } }; return S().g(); }
inline int g6(){ struct S{friend class T; int a=1;}; class T{public: int g(S&s){return s.a;}}; S s; return T().g(s); }
inline int g7(){ struct S{int g(){return 1;}}; struct S; S s; {struct S; struct S{int h(){return 1;}}; S().h();} return s.g(); }
struct K{ template<class U> struct I{ int m(U u){ struct L{U u; int g(){return u;}}; return L{u}.g(); } }; };
struct V{ int o; operator int(){ struct L{int g(){return 4;}}; return L().g(); } int operator+(int){ struct L{int g(){return 4;}}; return L().g(); } V(int){struct L{L(){v++;} ~L(){v++;}}; L l;} V(char c):V(3){struct L{L(){v++;} ~L(){v++;}}; L l;} };
inline int g8(){ enum E{A}; enum class F:char{B}; struct S{E e; int g(E,F){return 1;}}; return S().g(A,F::B); }
template<class T> auto ret_(){ struct R{T t;}; return R{}; }
template<class T> int use_(T){ return sizeof(T); }
inline int g9(int i){ if(i){struct S{int g(){return 1;}}; S().g();} else {struct S{int g(){return 1;}}; S().g();} for(;i;i--){struct S{int g(){return 1;}}; S().g();} struct S0{int g(){return 1;}}; return S0().g(); }
inline auto fa_(){ struct R{int g(){return 1;}}; return R(); }
auto fb_(){ struct R{int g(){return 1;}}; return R(); }
int first() { struct N{int g(){return 1;}}; C c; return f()+f2()+t<int>()+t2<int>()+t3<int>()+t4<int>()+t4<char>()+f5()+t5<int>()+s5()+f6()+f7()+c.m()+ns::z(1)+f9()+f11()+N().g(); }
int second() { return g1()+g2()+g3<int>()+g4()+g5()+g6()+g7()+K::I<int>().m(3)+V('c')+(V(1)+2)+g8()+use_(ret_<int>())+use_(ret_<char>())+g9(3)+fa_().g()+fb_().g()+use_(fa_())+use_(fb_()); }
int main()
{
    if (first() != 25)
        return 1;
    if (second() != 30)
        return 2;
    return 0;
}
