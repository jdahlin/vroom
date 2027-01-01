/* ... past the declaration of a variable by a jump, and by its own initializer: the bodies that are walked at all */
/* diag-vxx-flags: -std=c++23 -Wall -Wconditional-uninitialized -Wno-unused */
int again(int c) { for (;;) { int x; if (c > 2) return x; x = 1; c += x; } }
int past(int c) { if (c) goto L; int x; x = 1; c = 2; L: return x + c; }
int case_past(int c) { switch (c) { int x; x = 1; case 1: return x; default: x = 2; case 3: return x; } }
int own(int c) { int x; x = x + c; return x; }
int first(int c) { int x; x = c; return x; }
int cond(int c) { int x; if (c) x = 1; return x; }
int cond2(int c) { int x; if (c) { x = 1; } return x; }
int cond3(int c) { int x; c && (x = 1); return x; }
int step(int c) { int r = 0; for (int x; c; x = 1) r = x, c--; return r; }
int inner(int c) { int x; { x = 1; } return x; }
template <class T> T tp(T c) { T x; x = c; T y; if (c) y = x; return x + y; } template int tp(int);
int two(int c) { int x, y; x = c; if (x) y = 2; return x + y; }
int w(int c) { int x; while (c--) x = 1; return x; }
int cmp(int c) { int x; if (c) c = 2; else c = 3; x = c; return x; }
template <class T> T selft(T c) { T x = x; T y = y + c; return x + y; } template int selft(int);
int self1(int c) { int x = x; int y = y + c; return x + y; }
int *self2() { int *p = (int *)__builtin_malloc(sizeof(*p)); return p; }
int sw(int c) { switch (c) { case 0: { int x; x = 2; return x; } case 1: int y; y = 1; return y; default: return y; } }
int lam(int c) { int x; x = c; auto f = [&] { int z; if (c) z = 1; return z + x; }; return f(); }
