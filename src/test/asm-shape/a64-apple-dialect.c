/* The text of an asm statement in a function is in Apple's dialect on macOS: the lanes on the
 * instruction's name, a comment after a `;`.  (At file scope: vcc/apple-dialect.c.)
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O2
 * MATCH: _ones: (.*\n)*?\tfmov\tv\d+\.2d, #1\.0
 */
typedef double Lanes __attribute__((vector_size(16)));

Lanes ones(void)
{
    Lanes v;

    __asm__ volatile("fmov.2d\t%0, #1.0 ; both lanes" : "=w"(v));
    return v;
}
