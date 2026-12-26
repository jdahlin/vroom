/* A union of 64 bytes only through its alignment, with a 256-bit vector, is in one 512-bit
 * register on x86-64 System V, as in clang; so is a class that holds nothing else.
 *
 * Why: vcc asked for a vector as large as the class and used memory.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v4
 * TEXT: aligned_past: xmm1
 * TEXT: held: xmm1
 * NO-TEXT: overlapped: xmm1
 * NO-TEXT: made: %rdi
 */
typedef double v4 __attribute__((vector_size(32)));
extern "C" {
union wide { v4 a; float b __attribute__((aligned(64))); };
struct holds { wide a; };
union two_doubles { v4 a; double b[2] __attribute__((aligned(64))); };
double aligned_past(wide x, double d) { return d; }
double held(holds x, double d) { return d; }
double overlapped(two_doubles x, double d) { return d; }
wide made() { return {{1, 2, 3, 4}}; }
}
