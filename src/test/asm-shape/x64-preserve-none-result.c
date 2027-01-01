/* A preserve_none function returns the address of a result in memory, which it gets in %r12 and not in %rdi.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0 -O1 -O2
 * NO-MATCH: made: %rdi, .*%rax
 * MATCH: made: %r12
 */
struct large {
    long part[4];
};
__attribute__((preserve_none)) struct large made(long a)
{
    struct large result = {{a}};
    return result;
}
