/* cxx-run-requires: os!=windows */
/* (sema2 refuses, for the Microsoft ABI, a call that returns a closure object that holds a class with virtual bases) */
/* [class.mi]/4, [expr.dynamic.cast], [expr.typeid], [expr.delete],
   [except.handle]/3: objects of classes with virtual bases; [except.spec]:
   exception specifications that depend on template arguments */
//% flags -fexceptions -frtti
namespace std { class type_info { public: virtual ~type_info(); const char *n; bool same(const type_info &o) const { return n==o.n; } }; }
inline void *operator new(__SIZE_TYPE__, void *p) noexcept { return p; }
extern "C" int printf(const char *, ...);
int alive;
struct A { int a=1; A(){alive++;} A(const A&o):a(o.a){alive++;} virtual ~A(){alive--;} virtual int f(){return a;} };
struct B: virtual A { int b=2; }; struct C: virtual A { int c=3; };
struct D: B, C { int d=4; int sum() { return [this]{ return a+b+c+d; }(); }
  auto lam(){ return [=,*this]{ return a*1000+d; }; } };
struct P { int p=5; virtual int five(){ return p; } }; struct E: D, P { int e=6; };
template<class T> bool ne(T t) noexcept(noexcept(T(t))) { return noexcept(T(t)); }
template<class T, bool N> struct F { T t; F(T x) noexcept(N): t(x){} ~F() noexcept(N){} };
template<class T> struct G { T t; G() noexcept(noexcept(T())); G(const G&) = default; virtual ~G() noexcept(sizeof(T)==4){} };
template<class T> G<T>::G() noexcept(noexcept(T())) : t() {}
int main(){
  A *p = new D; printf("%d %d\n", p->f(), alive); B *q=dynamic_cast<B*>(p); C *r=dynamic_cast<C*>(q); D *d=dynamic_cast<D*>(r);
  printf("%d %d %d %d\n", q->b, r->c, d->d, 1);
  printf("%d %d %d\n", typeid(*p).same(typeid(D)), typeid(*r).same(typeid(D)), typeid(*q).same(typeid(B)));
  printf("%d\n", d->sum()); auto l=d->lam(); printf("%d %d\n", l(), alive);
  delete q; printf("%d\n", alive);
  A *es = new E[3]; delete[] dynamic_cast<E*>(es); printf("%d\n", alive);
  P *pe = new E; printf("%d\n", dynamic_cast<A&>(*pe).f()); delete dynamic_cast<E*>(pe); printf("%d\n", alive);
  try { E e; e.a=42; throw e; } catch (C &c) { printf("%d %d\n", c.a, typeid(c).same(typeid(E))); } printf("%d\n", alive);
  try { E e; throw &e; } catch (A *a) { printf("ptr\n"); }
  try { E *no=nullptr; throw no; } catch (A *a) { printf("null %d\n", a==nullptr); }
  try { try { D x; x.a=7; throw x; } catch (B b) { b.a=9; throw; } } catch (A &a) { printf("%d %d\n", a.a, a.f()); } printf("%d\n", alive);
  printf("%d %d\n", noexcept(F<int,true>(1)), noexcept(F<int,false>(1)));
  printf("%d %d %d\n", noexcept(G<int>()), noexcept(G<A>()), noexcept(G<double>()));
  printf("%d\n", ne(1)+ne(l)*10); printf("%d\n", noexcept(ne(1))+10*noexcept(ne(l)));
  A buf; alignas(D) char m[sizeof(D)]; D *z=new (m) D; z->~D(); printf("%d\n", alive);
}
