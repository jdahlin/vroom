/* clang's preserve_none: arguments in r12 to r15, rdi, rsi, rdx, rcx, r8, r9 (arm64: x20 to x28, x0 to x7), and a callee that
   keeps the frame pointer alone.  Each half may be compiled by another compiler. */
#define NONE __attribute__((preserve_none))
typedef long L;
struct pair { L a, b; };
struct big { L a, b, c; };
struct point { double x, y; };
NONE L ten(L a, L b, L c, L d, L e, L f, L g, L h, L i, L j);
NONE double mixed(int a, double x, L b, double y, float z);
NONE struct pair pair(struct pair s, L k);
NONE struct big big(struct big s, L k);
NONE struct point point(struct point s, signed char k);
NONE L calls_back(L a, L b, L (*back)(L));
typedef NONE L (*operation)(L *frame, L *stack, const unsigned char *code, L count, const void *table);
extern operation const operations[6];
NONE L start(L *frame, L *stack, const unsigned char *code, L count, const void *table);
L ordinary(L a, L b, L c, L d, L e, L f, L g);
double ordinary_floating(double a, double b, double c, double d);
