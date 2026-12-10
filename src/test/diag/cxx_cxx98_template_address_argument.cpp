/* diag-flags: -std=c++98 */
/* C++03 [temp.arg.nontype]/5: a pointer argument may take a qualification
   conversion; /1: a pointer parameter's argument is & id-expression (or an
   array or function), not a pointer object named for its value */
/* diag-differs: clang adds a note at the template parameter */
template<const volatile int *> struct X {};
int a[1];
X<a> x1;
int k;
X<&k> x2;
template<int *> struct A {};
extern int *const p;
A<p> b;
