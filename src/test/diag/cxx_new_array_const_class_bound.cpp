/* [expr.new]: a const object's array bound is converted by a const
   conversion function only */
/* diag-differs: clang words the discarded qualifier */
/* diag-flags: -std=c++11 */
struct B { operator int() { return 2; } };
int *f(const B &b) { return new int[b]; }
