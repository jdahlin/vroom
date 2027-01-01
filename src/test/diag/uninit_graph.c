/* -Wuninitialized, -Wsometimes-uninitialized and -Wconditional-uninitialized over loops, switches, setjmp, asm goto and computed goto */
//% flags -Wall -Wconditional-uninitialized
int g(int); _Noreturn void die(void); int setjmp(void*) __attribute__((returns_twice));
enum E { A, B };
int a1(int n) { for (int i = 0; i < n; i++) { int x; if (i) return x; x = 1; } return 0; }
int a2(int n) { int x; do { n += x; x = 1; } while (n); return n; }
int a3(int n) { for (;;) { int x; n += x; x = 2; } }
int a4(enum E e) { int x; switch (e) { case A: x = 1; break; case B: x = 2; break; } return x; }
int a5(enum E e) { int x; switch (e) { case A: x = 1; break; case B: x = 2; break; default: break; } return x; }
int a6(int c) { int x; if (!c) die(); else x = 1; return x; }
int a7(int c) { int x; while (!(x = g(c))) c++; return x; }
int a8(int c, int d) { int x; if (c || d) x = 1; return x; }
int a9(int c, int d) { int x; if ((c && d) || g(c)) x = 1; else g(2); return x; }
int b1(int c) { int x; switch (c) { case 1: case 2: break; case 3: x = 2; } return x; }
int b2(void) { int x; switch (2) { case 2: x = 1; } return x; }
int b3(int c) { int x; if (setjmp(0)) return x; x = c; return 0; }
int b4(int c) { int x; for (; c--; x = 1) g(c); return x; }
int b5(int c) { int x; for (; c; x = 1) if (g(c)) break; return x; }
int b6(int c) { int x; again: if (c) { x = 1; c--; goto again; } return x; }
int b7(int c) { int x; do { if (c) x = 1; } while (g(c)); return x; }
int b8(int c) { int x, y; if (c) x = y = 1; else y = 2; return c ? x + y : y; }
int b9(int c) { void *l = &&out; int x; if (c) goto *l; x = 1; out: return x; }
int c1(int c) { int x; asm goto("" : : : : out); x = 1; out: return x; }
int c2(int c) { int x; int y = c > 2 ? (x = 3) : 4; return x + y; }
int c3(int c) { int x; while (1) { if (c) { x = 1; break; } if (g(c)) break; } return x; }
int jump_past(int c) { if (c) goto L; int x; x = 1; c = 2; L: return x + c; }
int case_past(int c) { switch (c) { int x; x = 1; case 1: return x; default: x = 2; case 3: return x; } }
int again(int c) { for (;;) { int x; if (c > 2) return x; x = 1; c += x; } }
