/* The lanes chosen by a strict compare between the two values compared are one minps or maxps,
 * whose second operand is the result where they are equal or unordered.
 *
 * Why: Skia's min and max of a vector are if_then_else(a < b, a, b); mapping a rectangle takes
 * three, each a compare and four operations (matrix_*, mapRect_*: 2.8 times clang's time).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: smaller: minps
 * NO-TEXT: smaller: cmpps
 * TEXT: larger: maxps
 * NO-TEXT: larger: cmpps
 * TEXT: smaller_reversed: minps
 * NO-TEXT: smaller_reversed: cmpps
 * TEXT: larger_double: maxpd
 * NO-TEXT: larger_double: cmppd
 * TEXT: or_equal: cmpps
 * NO-TEXT: or_equal: minps
 * TEXT: third_value: cmpps
 * NO-TEXT: third_value: minps
 * TEXT: of_integers: pcmpgtd
 */
typedef float F16 __attribute__((vector_size(16)));
typedef int I16 __attribute__((vector_size(16)));
typedef double D16 __attribute__((vector_size(16)));
typedef long long L16 __attribute__((vector_size(16)));
template <class V, class M> static inline V choose(M c, V t, V e)
{
    return (V)(((M)t & c) | ((M)e & ~c));
}
extern "C" {
F16 smaller(F16 a, F16 b)
{
    return choose<F16, I16>(a < b, a, b);
}
F16 larger(F16 a, F16 b)
{
    return choose<F16, I16>(a > b, a, b);
}
F16 smaller_reversed(F16 a, F16 b)
{
    return choose<F16, I16>(a > b, b, a);
}
D16 larger_double(D16 a, D16 b)
{
    return choose<D16, L16>(a > b, a, b);
}
/* equal: the first (0.0 and -0.0 are), where minps gives the second */
F16 or_equal(F16 a, F16 b)
{
    return choose<F16, I16>(a <= b, a, b);
}
F16 third_value(F16 a, F16 b, F16 c)
{
    return choose<F16, I16>(a < b, a, c);
}
I16 of_integers(I16 a, I16 b)
{
    return choose<I16, I16>(a < b, a, b);
}
}
