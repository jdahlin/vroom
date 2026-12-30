/* A musttail call in a function with a stack guard is still a jump, behind the check, which takes x16 and x17: a
 * callee's address is not in them.  The statement of an if is no exception.
 *
 * TARGET: aarch64-linux-gnu
 * FLAGS: -fstack-protector
 * MATCH: direct: __stack_chk_fail
 * NO-MATCH: direct: \bbl\s+g\b
 * MATCH: indirect: __stack_chk_fail
 * COUNT: indirect: \bbr\s+x: 2
 * NO-MATCH: indirect: \bblr\b
 */
long g(long, long, long);
struct op {
    long (*fn)(const struct op *, long, long, long);
};
long direct(long n, long a, long b)
{
    volatile char pad[200];
    pad[n & 127] = 1;
    __attribute__((musttail)) return g(n - pad[n & 127], b, a);
}
long indirect(const struct op *program, long n, long a, long b)
{
    volatile char pad[200];
    pad[n & 127] = 1;
    if (!n)
        __attribute__((musttail)) return program[1].fn(program, n, a, b);
    __attribute__((musttail)) return program->fn(program, n - pad[n & 127], b, a);
}
