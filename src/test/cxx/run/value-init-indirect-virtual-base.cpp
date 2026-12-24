/* [dcl.init.aggr]/1: a class with an indirect virtual base is no aggregate:
   {} calls its constructor, which places the base */
#include <stdio.h>
struct VB { int v; };
struct Base : virtual VB { long long l; };
struct A : Base { int x; };
struct M : Base { long long q; M() {} };
struct D : virtual VB { long long l; int x; };
#define O(p, q) (int)((char *)&(p) - (char *)&(q))
int off(A *p) { return O(p->v, *p); } int off(Base *p) { return O(p->v, *p); }
int main() {
  A a; printf("A %d %d %d %d %d\n", O(a.v, a), O(a.x, a), O(a.l, a), off(&a), off((Base *)&a));
  A c{}; printf("A{} %d %d %d\n", O(c.v, c), off(&c), off((Base *)&c));
  M m; printf("M %d %d %d\n", O(m.v, m), O(m.q, m), off((Base *)&m));
  M n{}; printf("M{} %d %d\n", O(n.v, n), off((Base *)&n));
  D d{}; printf("D %d %d\n", O(d.v, d), O(d.x, d));
  A *h = new A(); printf("new %d\n", O(h->v, *h));
}
