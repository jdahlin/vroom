/* cxx-run-flags: -std=c++20 */
// [class.temporary]/6: the temporaries bound to references and reference
// members of static variables, at namespace scope and in a
// function, live as long as the variable.
extern "C" int printf(const char*,...);
struct V0{int p; V0():p(1){} ~V0(){printf("~V0 ");}}; struct V{int v; V():v(7){}}; struct W:V0,V{ int w=3; }; struct A{const V&v;};
A b={W()}; const V&nr=W(); const int&nm=W().w; const V&nc=static_cast<W&&>(W()); const V &ni = W{};
W make(){ return W(); } const V&nk=make(); const int&nq=make().v;
int f(){ static A s={W()}; static const V&r=W(); static const int&m=W().w; static const int&q=make().v; static A k={make()}; static const V&t=W(); static A ta={W()}; static const A&ra=A{W()};
 return s.v.v+r.v*2+m*3+q*4+k.v.v*5+t.v*6+ta.v.v*7+ra.v.v*8; }
int over(int n){ volatile char c[256]; for(int i=0;i<256;i++) c[i]=n; return c[n]; }
int main(){ printf("start %d ", over(3)); printf("%d ", f()); over(5); printf("%d ", f()); printf("%d %d %d %d %d %d %d %d\n", b.v.v,nr.v,nm,nc.v,ni.v,nk.v,nq,over(1)); }
