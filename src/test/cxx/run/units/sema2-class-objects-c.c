/* sema2-class-objects.cpp's other unit, C: the objects made and read by
   the C front end */
struct P { int x; int y; };
struct Big { long a; long b; long c; };
struct M { double d; int i; };
struct F { float a; float b; float c; };
union U { int i; float f; };
struct P make_p(int x, int y) { struct P p = {x, y}; return p; }
struct Big make_big(long a, long b, long c) { struct Big r = {a, b, c}; return r; }
struct M make_m(double d, int i) { struct M m = {d, i}; return m; }
struct F make_f(float a, float b, float c) { struct F f = {a, b, c}; return f; }
int read_p(struct P p) { return p.x * 10 + p.y; }
long read_big(struct Big b) { return b.a * 100 + b.b * 10 + b.c; }
int read_m(struct M m) { return (int)(m.d * 100) + m.i; }
int read_f(struct F f) { return (int)(f.a * 100 + f.b * 10 + f.c); }
int read_u(union U u) { return u.i; }
union U make_u(int i) { union U u; u.i = i; return u; }
static int failed;
void expect(long got, long want) { failed += got != want; }
int failures(void) { return failed; }
int read_global(struct P *p) { return p->x + p->y; }
