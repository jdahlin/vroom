/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T12: pointer conversions that do not exist, on clang's lines */
int *p = 0;
const int *r = p;
int **pp = 0;
int (*fp)(int) = 0;
int *a = 1;                    /* [conv.ptr]/1: no other integer */
long *b = p;                   /* another pointee */
int *c = r;                    /* [conv.qual]: const dropped */
const int **d = pp;            /* [conv.qual]/3: const not above */
void *e = r;                   /* [conv.ptr]/2: const dropped */
void *g = fp;                  /* a function is no object */
const int *i() { return p; }
int *j() { return r; }
