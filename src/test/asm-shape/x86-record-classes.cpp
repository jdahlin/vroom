/* Records that end in a flexible array, that hold a 256-bit vector, and _Atomic vectors, passed as clang passes them on x86-64 System V.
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
 * NO-TEXT: empty_member: xmm1
 * NO-TEXT: atomic_v8_result: %rdi
 * TEXT: atomic_v16: xmm1
 * TEXT: atomic_v32: xmm1
 * NO-TEXT: atomic_result: %rdi
 */
extern "C" {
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
struct empty {};
struct no_address { [[no_unique_address]] empty e; v4 a; };
double empty_member(no_address x, double d) { return d; }
typedef float v1 __attribute__((vector_size(8)));
typedef double v2 __attribute__((vector_size(16)));
_Atomic(v1) atomic_v8_result() { return v1{}; }
double atomic_v16(_Atomic(v2) x, double d) { return d; }
double atomic_v32(_Atomic(v4) x, double d) { return d; }
_Atomic(v4) atomic_result() { return v4{}; }
}
