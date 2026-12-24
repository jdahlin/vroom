/* diag-vxx-flags: -std=c++20 -fsema2 */
/* declarators sema2 does not analyse yet
   (doc/PLAN-sema2-migration.md) */
int x;
struct S {
};
int S::*member_pointer;        /* [dcl.mptr] */
extern char big[5000000000];  /* [dcl.array] */
