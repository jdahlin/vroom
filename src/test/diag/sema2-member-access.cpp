/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.ref] what E1.E2 and E1->E2 may not be, and [expr.ass]/1 an
   assignment to a member of a const object, as clang diagnoses them */
struct S { int x; };
struct T;
S s; S *p; T *t; int i;
int a = s.z;
int b = p.x;
int c = s->x;
int d = i.x;
int e = t->x;
int f = p->z;
int g = (*p).x;
struct M { int x; mutable int m; };
struct O { M s; };
extern const M cm;
extern const O co;
const M *q;
M made();
void h1() { cm.x = 1; }
void h2() { co.s.x = 2; }
void h3() { q->x = 3; }
void h4() { cm.m = 4; q->m = 5; }
void h5() { made().x = 6; }
