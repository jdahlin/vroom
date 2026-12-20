/* diag-vxx-flags: -std=c++20 -fsema2 */
/* declarators sema2 refuses until the step that analyses them
   (doc/PLAN-sema2.md, T4-T9) */
int x;
int (*function_pointer)(int);  /* [dcl.fct], T9 */
int *array[4];                 /* [dcl.array], T6 */
int &reference = x;            /* [dcl.ref], T5 */
struct S {
};
int S::*member_pointer;        /* [dcl.mptr] */
int *null = 0;                 /* [conv.ptr], T12 */
void const_pointer(int *const p);  /* [dcl.fct]/5, T8 */
void unnamed(int *);           /* an abstract-declarator, T7 */
void function_parameter(int f());  /* [dcl.fct]/5, T8 */
int *__restrict restricted;    /* [ext:gnu_restrict]: part of the type */
extern int *const __restrict volatile among_cv;
int *_Nonnull nonnull;         /* [ext:clang_nullability] */
