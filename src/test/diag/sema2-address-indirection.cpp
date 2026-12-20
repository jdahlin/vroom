/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T13: & and * ([expr.unary.op]), array-to-pointer and
   function-to-pointer ([conv.array], [conv.func]); accepted, as clang */
int x;
int *p = &x;
int **pp = &p;
int y = *p;
int z = **pp;
int &r = *p;
int &rx = *&x;
int *p2 = &*p;
int &rr = x;
int *pr = &rr;
const int cx = 2;
const int *pc = &cx;
int a[3];
int *q = a;                        /* [conv.array] */
const int *cq = a;                 /* then [conv.qual] */
void *vq = a;                      /* then [conv.ptr]/2 */
int (*pa)[3] = &a;
int *e = *pa;                      /* *pa is the array, then a pointer */
int m[2][3];
int (*row)[3] = m;
int *first = *m;
void *vm = &m;
int g(int);
int (*fp)(int) = g;                /* [conv.func] */
int (*fp2)(int) = &g;
int (&fr)(int) = g;
int (&fr2)(int) = *g;              /* *g: g as a pointer, then the function */
int (*fp3)(int) = *g;
int (*fp4)(int) = &*g;
int (*fp5)(int) = *******g;
int k()
{
    int v = 1;
    int *q = &v;
    return *q;
}
void v();
void (&&rv)() = v;                 /* [dcl.init.ref]/5.3.1: a function lvalue */
volatile int elements[3];
void discard_array() { elements; } /* [expr.context]/2: an array is not read */
