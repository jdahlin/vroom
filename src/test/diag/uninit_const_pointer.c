/* -Wuninitialized-const-pointer: &v passed as a pointer to const, and nothing else */
//% flags -Wall -Wno-unused
void cp(const int *); void cv(const void *); void w(int *);
void h() { int x; cp(&x); }
void h1() { int x; cv(&x); }
void h2() { int x; cp(&x); int y = x; w(&y); }
void h3() { struct { int a; } s; cv(&s); int *p; cp(p); int c; cp((const int *)&c); }
void h4(int c) { int x; if (c) x = 1; cp(&x); }
