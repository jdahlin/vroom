/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T6: arrays refused until a later step */
int x[2];
int a[0];                      /* [ext:gnu_zero_length_array] */
int n = 3;
int b[n];                      /* [ext:clang_vla] */
void c() { int m = 2; int v[m]; }
int d = x;                     /* [conv.array] */
int g(int);
int e = g(x);
int (&f)[2] = x;               /* [dcl.init.ref] */
void h(int p[2]);              /* [dcl.fct]/5, T8 */
struct S {
    int size;
    int tail[];                /* a flexible array member */
};
int i[3'000'000'000];          /* not an int literal */
int j [[maybe_unused]];        /* [dcl.attr.grammar]/5, read as no suffix */
void k [[noreturn]] ();
typedef float l __attribute__((vector_size(16)));   /* [ext:gnu_attributes] */
