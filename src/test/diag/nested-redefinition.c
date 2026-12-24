/* C11 6.7.2.3p6: a type is defined once, so not within its own definition */
struct S { struct S { int a; } b; int c; } s;
int size = sizeof(s.c);
union U { int a; struct { union U { int b; } x; } y; };
enum E { A = sizeof(enum E { B }) };
struct T { struct T { struct T { int c; } a; } b; int z; };
/* fine: a declaration, and another scope's own type */
struct Q { struct Q *p; struct R { struct Q *q; } r; };
int f(void) { struct Q { int i; } q = { 1 }; return q.i; }
