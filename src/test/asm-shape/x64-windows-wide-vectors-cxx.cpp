/* Windows x64 passes a vector wider than the registers by the addresses of its parts, and returns it in several
 * registers, as clang does.
 *
 * Why: it was passed by one address and returned through a pointer, so a function of clang's read its arguments from
 * the wrong registers.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: sum: \(%rcx\)(?:.*\n)*.*\(%rdx\)
 * TEXT: sum: \(%r8\)
 * TEXT: sum: \(%r9\)
 * TEXT: sum: %xmm1
 * NO-TEXT: with_avx: %r8
 * TEXT: with_avx: %ymm0
 */
typedef float wide __attribute__((vector_size(32)));
extern "C" wide sum(wide a, wide b)
{
    return a + b;
}
extern "C" __attribute__((target("avx"))) wide with_avx(wide a, wide b)
{
    return a + b;
}
