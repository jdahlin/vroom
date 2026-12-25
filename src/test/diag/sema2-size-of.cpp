/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [expr.sizeof]/1 and [expr.alignof]/1, what they may not be
   applied to, and a failed static_assert's operands spelled as clang
   spells them, as clang diagnoses them */
struct S;
struct E {};
int f(int);
unsigned long a1 = sizeof(S);
unsigned long a2 = alignof(S);
unsigned long a3 = sizeof(int[]);
unsigned long a4 = sizeof(f);
unsigned long a5 = sizeof(void);
S *p;
unsigned long a6 = sizeof *p;
int a;
static_assert(sizeof(E) == 2);
static_assert(sizeof a == 2);
static_assert(alignof(int) == 2);
static_assert(sizeof(int *) == 2);
static_assert(sizeof (a) == 2);
static_assert(sizeof(E[2]) == 3);
