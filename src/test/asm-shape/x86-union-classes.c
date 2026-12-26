/* C records whose class on x86-64 System V is merged from several members, as clang has them:
 * a union with a 16-byte vector after another member, an unnamed bit-field between members, a
 * union aligned past its vector.
 *
 * Why: the vector was taken only as the first member of its eightbytes, an unnamed bit-field
 * gave its eightbyte INTEGER, and padding ended a wide register: vcc read another register or
 * stack slot than a caller compiled by clang wrote.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v4
 * TEXT: after_float: xmm1
 * TEXT: after_doubles: xmm2
 * TEXT: twice: xmm1
 * TEXT: after_int: movl\s+%esi, %eax
 * TEXT: beside_unnamed: xmm2
 * TEXT: beside_named: xmm1
 * TEXT: before_unnamed: movl\s+%edi, %eax
 * TEXT: aligned_past: xmm1
 * NO-TEXT: made: %rdi
 */
typedef double v2 __attribute__((vector_size(16)));
typedef double v4 __attribute__((vector_size(32)));
union one_float { float a; v2 b; };
union two_doubles { double a[2]; v2 b; };
union two_vectors { v2 a; v2 b; };
union one_int { int a; v2 b; };
struct unnamed_between { float a; int : 5; float b; };
struct named_between { float a; int x : 5; float b; };
struct unnamed_last { double a; int : 5; };
union wide { v4 a; float b __attribute__((aligned(64))); };
double after_float(union one_float x, double d) { return d; }
double after_doubles(union two_doubles x, double d) { return d; }
double twice(union two_vectors x, double d) { return d; }
int after_int(union one_int x, int k) { return k; }
double beside_unnamed(struct unnamed_between x, double d) { return d; }
double beside_named(struct named_between x, double d) { return d; }
int before_unnamed(struct unnamed_last x, int k) { return k; }
double aligned_past(union wide x, double d) { return d; }
union wide made(void) { union wide x = {{1, 2, 3, 4}}; return x; }
