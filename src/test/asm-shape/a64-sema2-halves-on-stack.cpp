/* sema2: AAPCS64 C.3: a homogeneous aggregate of _Float16 that no vector
 * register is left for is on the stack as it is in memory, its members two
 * bytes apart, and the next argument at the next eight.
 *
 * Why: its members were four bytes apart, as float's are, which only a
 * caller or callee of another compiler shows.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: after: ldr\td[0-9]+, \[x29, #40\]
 * NO-MATCH: after: #48\]
 */
struct Halves {
    _Float16 a, b, c;
};
extern "C" {
double after(double, double, double, double, double, double, Halves, double,
             double, double z)
{
    return z;
}
}
