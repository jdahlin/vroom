/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [stmt.pre]/4, [except.handle]/2, [class.conv.fct]/1: no class or enumeration
   is defined there; [stmt.pre]: a template-declaration is no statement */
void f()
{
    if (struct J {} *p = nullptr) {}
    while (struct M {} *m = nullptr) {}
    switch (enum N { n } o = n) {}
    if (int j = 0; int i = j) {}
}
struct Conversion { operator struct O {}(); };
void g()
{
    try {} catch (struct P *) {} catch (struct R {} *) {}
}
template <class T> void h(T a) { template k<int>(a); }
/* [basic.scope.pdecl]/7: named by a friend function's declaration, a class
   is declared; by a friend class's, it is not */
class A { friend class B *f(); friend struct C; friend struct D *g(struct E *); };
B *b;
D *d;
E *e;
C *c;
