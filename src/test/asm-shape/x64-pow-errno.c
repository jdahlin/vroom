/* pow(x, 2) stays a call where errno is looked at: it is ERANGE when the square overflows
 * (gcc-dg/errno-2.c), as in clang.  A power that cannot overflow needs no call.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: square: jmp
 * WITHOUT: same: call|jmp
 * WITHOUT: one: call|jmp
 */
double pow(double, double);
double square(double x) { return pow(x, 2.0); }
double same(double x) { return pow(x, 1.0); }
double one(double x) { return pow(1.0, x); }
