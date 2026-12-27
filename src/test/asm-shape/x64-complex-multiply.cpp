/* A product of complex values is made in place, and the helper is a tail call when both of its
 * parts are NaN (src/test/cxx/run/complex-product-infinite.cpp runs that path).
 *
 * Why: std::complex's operator* called __muldc3 every time: a third of CoyoteBench/fftbench's
 * cycles, 1.07 of clang's at -O1 and 0.96 without.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: _Z1mCdS_: ucomisd\t(%xmm\d+), \1\n\tjnp\t
 * NO-TEXT: _Z1mCdS_: \tcallq
 */
_Complex double m(_Complex double x, _Complex double y)
{
    return x * y;
}
