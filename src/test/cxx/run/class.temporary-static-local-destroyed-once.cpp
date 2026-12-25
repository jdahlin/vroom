/* cxx-run-flags: -std=c++20 */
// [class.temporary]/6: a static local's reference member keeps its temporary,
// destroyed with the program and not at the end of the declaration.
extern "C" int printf(const char*,...);
struct D{int n; D(int k):n(k){} ~D(){printf("~%d ",n); n=0;}}; struct A{const D&d=D(3);}; struct A2{const D&d;};
static A2 g={D(9)}; 
int f(){ static A s={}; return s.d.n; }
int f2(){ static A2 s={D(4)}; return s.d.n; }
int f3(){ static const A2&r=A2{D{5}}; return r.d.n; }
int f4(){ static A2 s={D(6)}; return s.d.n; }
int f5(){ static const D&r=D(7); return r.n; }
int f6(){ static A2 s{D(8)}; return s.d.n; }
int main(){ for(int i=0;i<2;i++){ printf("[%d]",f()); printf("[%d]",f2()); printf("[%d]",f3()); printf("[%d]",f4()); printf("[%d]",f5()); printf("[%d]\n",f6()); } printf("[%d]\n", g.d.n); }
