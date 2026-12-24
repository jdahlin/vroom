/* [impl.clang]: a static local variable has the visibility of the outermost
   function it is in: neither #pragma GCC visibility nor an attribute of its own
   counts, else a shared object and the program would each have a singleton */
#define D __attribute__((visibility("default")))
#define H __attribute__((visibility("hidden")))
struct D Outer { static int &before(){static int out; return out;} };
#pragma GCC visibility push(hidden)
struct D Registry { static Registry &instance(){static Registry r; return r;} int n; int &nm(){ static int loc; return loc; } };
template<class T> struct D TReg { static T &instance(){static T tr; return tr;} };
template<class T> D T &fnt(){ static T ft; return ft; }
template<class T> T &hidt(){ static T hh; return hh; }
D inline int &fin(){ static int fi; return fi; }
inline int &fhid(){ static int fh; return fh; }
extern "C" D inline int &cin_(){ static int ci; return ci; }
D inline int &attr(){ H static int ah; return ah; }
D inline int &lam(){ return []() -> int & { static int la; return la; }(); }
D inline int &loc(){ struct L { static int &g(){ static int ll; return ll; } }; return L::g(); }
struct Hid { D static int &m(){ static int hm; return hm; } static int &p(){ static int hp; return hp; } };
D int &plain(){ static int pl; return pl; }
struct Guarded { Guarded() : n(1) {} ~Guarded() {} int n; };
D inline Guarded &g(){ static Guarded gg; return gg; }
#pragma GCC visibility pop
inline int &normal(){ H static int na; return na; }
H inline int &hf(){ D static int hd; return hd; }
namespace H ns { inline int &q(){ static int nq; return nq; } }
int main(){ return g().n - 1 + Outer::before()+Registry::instance().n+Registry().nm()+TReg<int>::instance()+fnt<int>()+hidt<int>()+fin()+fhid()+cin_()+attr()+lam()+loc()+Hid::m()+Hid::p()+plain()+normal()+hf()+ns::q()+TReg<Hid>::instance().p()+(int)sizeof(fnt<Hid>()) - 1; }
