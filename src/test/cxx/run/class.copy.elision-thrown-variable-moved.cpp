/* cxx-run-requires: os!=windows */
/* (sema2 refuses try and throw for the Microsoft ABI; its thrown types have no names yet) */
/* [class.copy.elision]/3: a thrown variable is moved from, unless its scope is
   outside the innermost try-block; closure objects with a class captured by
   copy are copied, moved and thrown */
//% flags -fexceptions
extern "C" int printf(const char *, ...);
template<class T> T mv(T t){ return t; }
int copies, moves, dead;
struct V { int v; V(int v):v(v){} V(const V&o):v(o.v){copies++;} V(V&&o):v(o.v){o.v=-1; moves++;} ~V(){dead++;} };
struct A { virtual ~A(){} int a=1; }; struct B: virtual A { int b=2; }; struct C: virtual A { int c=3; }; struct D: B, C { int d=4; V v{9}; };
template<class T> int thrower(T x){ try { throw x; } catch(T &y){ return y.v; } }
template<class T> int inside(int i){ try { T x(i); throw x; } catch(const T &y){ return y.v; } }
int ref(V&& r){ try { throw r; } catch(V &y){ return y.v; } }
int fn(V p) { throw p; }
int fn2(V p) try { throw p; } catch(V &e) { return e.v; }
template<class T> int fn3(T p) try { throw p; } catch(T &e) { return e.v; }
int main(){ printf("%d ", fn2(V(1))+fn3(V(2))); printf("%d %d\n", copies, moves);
 { V l(3); try { throw l; } catch(V&e){ printf("%d %d %d\n", e.v, copies, moves);} }
 try { V l(4); throw l; } catch(V e){ printf("%d %d %d\n", e.v, copies, moves);}
 printf("%d\n", thrower(V(5))); printf("%d %d\n", copies, moves);
 printf("%d\n", inside<V>(6)); printf("%d %d\n", copies, moves);
 printf("%d\n", ref(V(7))); printf("%d %d\n", copies, moves);
 try { fn(V(8)); } catch(V &e){ printf("%d %d %d\n", e.v, copies, moves);} 
 copies=moves=0;
 try { D d; d.a=11; d.v.v=12; throw d; } catch(A &a){ printf("%d %d %d %d\n", a.a, dynamic_cast<D&>(a).v.v, copies, moves);} 
 try { D d; d.a=21; throw d; } catch(C c){ printf("%d %d %d %d\n", c.a, c.c, copies, moves);} 
 { V k(13); copies=moves=0; auto l=[k]{ return k.v; }; auto m=l; auto n=mv(l); printf("%d %d %d\n", m()+n(), copies, moves);
   auto g=[w=V(2)](auto x) mutable { return w.v+=x; }; auto h=g; h(1); printf("%d %d\n", h(1), g(1));
   try { throw l; } catch(decltype(l) &e){ printf("%d\n", e());} }
 printf("%d\n", dead);
}
