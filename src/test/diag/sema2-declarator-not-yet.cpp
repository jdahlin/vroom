/* diag-vxx-flags: -std=c++20 -fsema2 */
/* declarators sema2 refuses until the step that analyses them
   (doc/PLAN-sema2.md, T4-T9) */
int x;
struct S {
};
int S::*member_pointer;        /* [dcl.mptr] */
extern char big[5000000000];  /* [dcl.array] */
