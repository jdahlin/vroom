/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T12: null pointer, qualification and void pointer conversions
   ([conv.ptr], [conv.qual]); accepted, as clang does */
int *p = 0;                        /* [conv.ptr]/1: null pointer constants */
int *q = nullptr;
int *x = 0x0;
int **t = 0;
int (*fp)(int) = 0;
int *const cp = nullptr;
const int *r = p;                  /* [conv.qual] */
const volatile int *rv = r;
int **pp = 0;
const int *const *ok = pp;
const int *const *const *deep = 0;
volatile int *const *vc = 0;
const volatile int *const *vc2 = vc;
void *vp = p;                      /* [conv.ptr]/2 */
const void *cvp = r;
const volatile void *cvvp = vp;
void *vpp = pp;
int *s = p;                        /* the identity */
int *f(int *a) { return a; }
const int *g() { return 0; }
