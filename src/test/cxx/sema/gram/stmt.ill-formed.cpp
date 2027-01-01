// Function bodies the rules of S1c find ill-formed (statements, block
// scope, jumps, switch, return, calls), one per line, and their near
// misses that are well-formed: vtest sema compares each verdict
// with clang's.
void v1() { return 1; } /*% error */
int i1() { return; } /*% error */
void v2() { return {}; } /*% error */
void v3() { return v1(); }
int i2() { return v1(); } /*% error */
void sw(int n) { switch (n) { case 1: int x = 1; case 2: break; } } /*% error */
void sw2(int n) { switch (n) { case 1: { int x = 1; } case 2: break; } }
void g1() { goto L; int x = 1; L: ; } /*% error */
void g2() { goto L; int x; L: ; }
void g3() { L: ; L: ; } /*% error */
void g4() { goto M; } /*% error */
void b1() { break; } /*% error */
void c1() { switch (1) { continue; } } /*% error */
void d1(int n) { switch (n) { default: default: ; } } /*% error */
void d2(int n) { switch (n) { case 1: case 1: ; } } /*% error */
void d3(char n) { switch (n) { case 300: ; } }
void d4(int n) { switch (n) { case 0x100000000: ; } } /*% error */
void d5(int n) { switch (n) { case n: ; } } /*% error */
void p1(int a) { int a; } /*% error */
void p2(int a) { { int a; } }
void f1() { for (int i = 0;;) { int i; } } /*% error */
void f2() { if (int i = 1) { int i; } else { int i; } } /*% error */
int h(int, int);
void call1() { h(1); } /*% error */
void call2() { h(1, 2, 3); } /*% error */
void call3() { h(1, 2); int *p = 0; h(p, 2); } /*% error */
void loc1() { int x; int x; } /*% error */
void loc2() { typedef int T; typedef int T; typedef long T; } /*% error */
void loc3() { inline int x = 1; } /*% error */
void var(...);
void call4() { var(v1()); } /*% error */
void call6() { var(1, 2.0); }
int i3(int &r) { return r; }
long l1(int a) { return a; }
int &lr(int &r) { int &q = r; return q; }
void n1() { int a[2] = {1, 2}; }
void n2() { char c = {300}; } /*% error */
void s1() { switch (1.0) { } } /*% error */
void w1() { while (int i = 0) { int i; } } /*% error */
void cond1() { if (int f() = 0) ; } /*% error */
void fp1() { void (*p)(int) = 0; p(1); p(); } /*% error */
void ex1() { extern int e; }
void st1() { static int s = 1; static int s2 = s; }

// [ext:clang_vla]: a jump into the scope of a variable length array, bypassing
// its declaration, is ill-formed whether or not it is initialized.
void vla_goto(int n) { goto L; int v[n]; L: v[0] = 1; } /*% error */
void vla_case(int n) { switch (n) { case 1: int v[n]; v[0] = 0; break; default: v[0] = 1; } } /*% error */
void vla_ok_block(int n) { switch (n) { case 1: { int v[n]; v[0] = 0; } break; default: break; } }
void vla_ok_back(int n) { L: int v[n]; v[0] = 0; if (n--) goto L; }
void vla_ok_out(int n) { { int v[n]; v[0] = 0; goto out; } out:; }
void vla_ok_over_block(int n) { goto L; { int v[n]; v[0] = 0; } L:; }
