/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: the operators' operands the model has not yet: pointers of +, -
   and the comparisons, floating-point operands, class operands */
int *p;
int *a = p + 1;
bool b = p == p;
double d;
double e = d * 2;
double f = -d;
struct S {
};
S s;
int g = s + 1;
int h = -s;
