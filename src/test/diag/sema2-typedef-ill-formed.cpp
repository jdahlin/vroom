/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.typedef]: what a typedef-name may not do */
typedef int A;
typedef long A;             /* /6: another type */
int b;
typedef int b;              /* [basic.scope.declarative] */
typedef int C;
struct C {                  /* /7: a class of a typedef-name's name */
};
struct D {
    typedef int E;
    typedef int E;          /* /4: twice in a class */
};
