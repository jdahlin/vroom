/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.meaning], [dcl.ptr]: declarators that give another type than an
   earlier declaration, and pointers where a rule wants another type */
int *a;
extern int **a;               /* [basic.link]/11 */
const int *b;
extern int *const b;          /* const is on the pointee, not the pointer */
int *(c);
extern int c;
int *const volatile d = a;
extern int *d;                /* the pointer's cv-qualifier-seq counts */
const int *const *e;
extern const int **e;         /* the middle pointer's const */
extern int *const *e;         /* the innermost int's const */
int *volatile *g;
extern int *const *g;         /* volatile is not const */
typedef int *Pointer;
typedef const int *Pointer;   /* [dcl.typedef]/6 */
int *f();
int f();                      /* [over.load]/2.1 */
int *main()                   /* [basic.start.main]/3 */
{
    return 0;
}
