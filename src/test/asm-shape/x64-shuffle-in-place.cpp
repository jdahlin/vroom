/* A shuffle that x86-64 makes over its first operand is made in that operand's register, with no
 * copy beside it, and a vector's own half is not copied out first (Skia's scale and translation of
 * a rectangle: three movaps in 20 instructions).  Floats are joined by the floats' instruction.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * WITH: both: unpcklps
 * WITH: both: shufpd
 * WITHOUT: both: movaps
 * WITHOUT: both: punpcklqdq
 * WITH: outer: shufps
 * WITHOUT: outer: movaps
 * WITHOUT: outer: pshufd
 */
typedef float float4 __attribute__((vector_size(16)));

/* {a, b, a, b} */
extern "C" float4 both(float a, float b)
{
    return (float4){a, b, a, b};
}

/* the first's high half and the second's low one */
extern "C" float4 outer(float4 x, float4 y)
{
    x = x * x;
    y = y + y;
    return __builtin_shufflevector(x, y, 2, 3, 4, 5);
}
