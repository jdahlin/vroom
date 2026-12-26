/* Records that end in a flexible array, that hold a 256-bit vector, or are _Atomic, passed as clang passes them on x86-64 System V.
 *
 * Why: what class such a record is of is clang's choice, and vcc's differed: it read
 * another register or stack slot than a caller compiled by clang wrote.  The abi suites
 * have both sides from vcc, which agree with each other either way.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v3
 * TEXT: flexible: movl\s+%edi, %eax
 * TEXT: nested: movl\s+%edi, %eax
 * TEXT: zero_length: movl\s+%esi, %eax
 * NO-TEXT: beside: xmm1
 * NO-TEXT: before: xmm1
 * TEXT: alone: xmm1
 * TEXT: overlapped: xmm1
 * NO-TEXT: overlapped_integer: xmm1
 * NO-TEXT: atomic_wide: xmm1
 * TEXT: atomic_complex: \(%rdi\)
 * TEXT: empty_size: movl\s+\$1, %eax
 * TEXT: empty_beside: movl\s+\$8, %eax
 */
struct ends { int b; int z[]; };
struct holds { int b; struct { int c; int z[]; } t; };
struct zero { int b; int z[0]; };
int flexible(struct ends s, int k) { return k; }
int nested(struct holds s, int k) { return k; }
int zero_length(struct zero s, int k) { return k; }
typedef double v4 __attribute__((vector_size(32)));
struct one { v4 a; };
struct after_nothing { int z[0]; v4 a; };
struct before_nothing { v4 a; int z[0]; };
union doubles { v4 a; double b[4]; };
union integer { v4 a; int b; };
double beside(struct after_nothing x, double d) { return d; }
double before(struct before_nothing x, double d) { return d; }
double alone(struct one x, double d) { return d; }
double overlapped(union doubles x, double d) { return d; }
double overlapped_integer(union integer x, double d) { return d; }
double atomic_wide(_Atomic(struct one) x, double d) { return d; }
_Atomic(_Complex long double) atomic_complex(void) { return 1.0L; }
struct empty {};
struct holds_empty { _Atomic(struct empty) x; int y; };
int empty_size(void) { return sizeof(_Atomic(struct empty)); }
int empty_beside(void) { return sizeof(struct holds_empty); }
