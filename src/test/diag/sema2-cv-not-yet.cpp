/* diag-vxx-flags: -std=c++20 -fsema2 */
/* cv-qualification sema2 refuses until the rule that needs it */
int parameter(const int p);   /* [dcl.fct]/5, T8 */
typedef const int ConstInt;
int through_typedef(ConstInt p);
struct S {
    const int member;         /* [class.default.ctor]/2.4 */
};
struct T {
};
const T t;                    /* [dcl.init]/7: a class type */
