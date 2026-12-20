/* diag-vxx-flags: -std=c++20 -fsema2 */
/* cv-qualification sema2 refuses until the rule that needs it */
typedef const int ConstInt;
struct S {
    const int member;         /* [class.default.ctor]/2.4 */
};
struct T {
};
const T t;                    /* [dcl.init]/7: a class type */
struct Volatile { int m; };
volatile Volatile volatile_object;
void discard_volatile_object() { volatile_object; } /* [expr.context]/2 */
