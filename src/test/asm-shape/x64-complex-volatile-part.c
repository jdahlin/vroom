/* A volatile complex read whole for one part of a sum (__real__ (v + c), __imag__, a cast to
 * double, d += v and d -= v into a real d) still reads both of its parts, as clang: a volatile object's value is one access of
 * each word, used or not.  v += z keeps reading and writing each part in place.
 *
 * Why: CodeRabbit on #1191 (the parts read straight from a variable must stay volatile).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: re: v\(%rip\)
 * TEXT: re: v\+8\(%rip\)
 * TEXT: im: v\(%rip\)
 * TEXT: im: v\+8\(%rip\)
 * TEXT: sc: v\(%rip\)
 * TEXT: sc: v\+8\(%rip\)
 * TEXT: radd: v\(%rip\)
 * TEXT: radd: v\+8\(%rip\)
 * TEXT: rsub: v\(%rip\)
 * TEXT: rsub: v\+8\(%rip\)
 */
volatile double _Complex v;
double re(void) { return __real__(v + (1.0 + 2.0i)); }
double im(void) { return __imag__(v + (1.0 + 2.0i)); }
double sc(void) { return (double)(v + 1.0); }
void acc(double _Complex z) { v += z; }
double d;
void radd(void) { d += v; }
void rsub(void) { d -= v; }
