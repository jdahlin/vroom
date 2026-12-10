/* [expr.add]/2: subtraction of pointers needs pointers to object types */
/* diag-differs: clang words it "arithmetic on pointers to the function type 'void ()'" */
void f();
int n = &f - &f;
void *a, *d;
int m = d - a;
