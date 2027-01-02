/* An _Atomic vector of 16 bytes is passed and returned in a vector register on arm64, as the vector is.
 *
 * Why: clang does, and it was in two general registers, which no caller of clang's wrote.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * (str q0, [x16] and ldr q0, [x0])
 * MATCH: take: 0x3d800200
 * NO-MATCH: take: str\tx2
 * MATCH: give: 0x3dc00000
 */
typedef float four __attribute__((vector_size(16)));
void take(four *to, _Atomic four x)
{
    *to = x;
}
_Atomic four give(four *from)
{
    return *from;
}
