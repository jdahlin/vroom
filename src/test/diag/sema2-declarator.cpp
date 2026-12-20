/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.meaning], [dcl.ptr]: declarators compose their type from the
   outside in; each redeclaration below must give the same type as the
   first ([basic.link]/11), whatever the parentheses.  No diagnostic. */
int *a;
extern int *(a);
extern int (*a);
int **b;
extern int *(*b);
extern int (*(*b));
int *const c = a;
extern int *const (c);
const int *d;
extern int const *d;
int const *const e = d;
void *f;
volatile int *h, *const volatile g = h;
int *returns_pointer();
int *(returns_pointer)();
int *takes_pointer(int *p, const int *q);
int *takes_pointer(int *(p), const int *(q))
{
    return p;
}
typedef int *IntPointer;
IntPointer i = a;
extern int *i;
typedef const IntPointer ConstIntPointer;
extern ConstIntPointer c;
const int *const *volatile *k;
extern int const *const *volatile *(k);
int *const const l = a;        /* clang warns of the repeated const */
extern int *const l;
const volatile void *m;
extern volatile const void *m;
struct Incomplete;             /* [basic.compound]/3: a pointer to an */
Incomplete *n;                 /* incomplete type is a complete type */
Incomplete **o;
struct S {
    int *member;
};
S *j;
extern struct S *(j);
int main()
{
    int *local = a;
    int **pointer = b;
    return 0;
}
