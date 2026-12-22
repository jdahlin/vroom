/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 recovery inside expressions (doc/PLAN-sema2-recovery.md, SR5): the
   operands, arguments and initializer-clauses that do not depend on a
   failed one are analysed too */

#define REFUSED ({ typedef float M __attribute__((matrix_type(2, 2))); 1; })

int f(int, int, int);

struct P {
    int a, b, c;
    P(int, int);
};
struct Q {
    int a, b, c;
};

void operands(int *p, bool c)
{
    int x = 0;
    REFUSED + REFUSED;
    REFUSED && REFUSED;
    REFUSED, REFUSED;
    x = REFUSED + undeclared_one;
    REFUSED += REFUSED;
    c ? REFUSED : REFUSED;
    p[REFUSED] = REFUSED;
}

/* (a name not found is not reported: argument-dependent lookup would need
   the arguments' types) */
void arguments()
{
    f(REFUSED, REFUSED, REFUSED);
    undeclared_function(REFUSED, REFUSED);
    P(REFUSED, REFUSED);
    new P(REFUSED, REFUSED);
    new (REFUSED) int(REFUSED);
}

void lists()
{
    int a[] = {REFUSED, REFUSED, REFUSED};
    Q q{REFUSED, REFUSED, REFUSED};
}

/* the operand of a cast to a type a refused declaration would have named */
void casts()
{
    typedef float A __attribute__((matrix_type(2, 2)));
    (A)REFUSED;
    static_cast<A>(REFUSED);
    A{REFUSED};
    A(REFUSED, REFUSED);
}

/* narrowing elements, each one diagnosed */
struct N {
    char a, b;
};
void narrowing()
{
    char array[] = {1000, 2000};
    N n{1000, 2000};
}

/* a call no conversion makes viable is reported once */
struct R {
    R(int, int);
};
void conversions(int *p)
{
    f(p, 1, p);
    R r(p, p);
}

/* [temp.deduct]/7: a substitution stops at its first failure */
template <class T> decltype(T::missing + T::other) trapped(int);
template <class T> int trapped(long);
int chosen = trapped<int>(0);
