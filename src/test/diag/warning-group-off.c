/* diag-flags: -pedantic -Wno-gnu -Wall -Wno-unused */
/* a group switched off takes its subgroups with it, before or after -pedantic */
int f(int a) { return ({ a; }); }
void g(int a) { a == 1; }
enum { last, };
struct { int a; union { int b; }; } one;
int h(int a) { return a ?: 1; }
