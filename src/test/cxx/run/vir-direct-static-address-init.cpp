// [basic.start.static] a pointer to a static object or function, and one through a reference, as initializer
extern "C" int printf(const char *, ...);
int g = 5;
int &ref = g;
int fn() { return 9; }
int *p = &g;
int *q = &ref;
int (*fp)() = &fn;
struct S { int *a; int (*f)(); } s = {&g, fn};
int main() { printf("%d %d %d %d %d\n", *p, *q, fp(), *s.a, s.f()); }
