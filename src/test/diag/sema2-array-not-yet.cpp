/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T6: arrays refused until a later step */
int x[2];
int a[0];                      /* [ext:gnu_zero_length_array] */
int (&&f)[2] = x;              /* [dcl.init.ref] */
struct S {
    int size;
    int tail[];                /* a flexible array member */
};
int i[3'000'000'000];          /* not an int literal */
typedef float l __attribute__((swift_error(2, 2)));   /* [ext:gnu_attributes] */
